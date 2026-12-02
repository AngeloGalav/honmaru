"""Identify Sony SDK / C runtime functions so they can be labelled and excluded.

Evidence used, strongest first:
  1. EE kernel syscall stubs (`li v1, N; syscall; jr ra; nop`) -> exact names.
  2. Strings a function references (library messages such as "libpad: ...",
     "sceCdRead ...", IRX module names, printf tables).
  3. Link order: libraries are linked as contiguous runs of functions, so
     unlabelled functions between two functions of the same library inherit it.
  4. Game C++ code has .eh_frame FDEs; libraries compiled as C/asm do not, so
     functions without FDEs after the last FDE-covered function are runtime code.
  5. Hardware registers a function without FDEs accesses (IPU, its DMA channels, the
     other DMA channels, GS privileged registers).
  6. The SDK block: the libraries are linked as one run of functions without FDEs.
     Unlabelled functions without FDEs in that run are SDK code of an unknown library
     ("sdk"). (Tekken 4: 0x0027FF80 up to the runtime region.)
"""
import re

from .mips import Insn, JR_RA

SYSCALLS = {
    0x01: "ResetEE", 0x02: "SetGsCrt", 0x04: "Exit", 0x06: "LoadExecPS2", 0x07: "ExecPS2",
    0x10: "AddIntcHandler", 0x11: "RemoveIntcHandler", 0x12: "AddDmacHandler", 0x13: "RemoveDmacHandler",
    0x14: "_EnableIntc", 0x15: "_DisableIntc", 0x16: "_EnableDmac", 0x17: "_DisableDmac",
    0x18: "SetAlarm", 0x19: "ReleaseAlarm",
    0x20: "CreateThread", 0x21: "DeleteThread", 0x22: "StartThread", 0x23: "ExitThread",
    0x24: "ExitDeleteThread", 0x25: "TerminateThread", 0x27: "DisableDispatchThread",
    0x28: "EnableDispatchThread", 0x29: "ChangeThreadPriority", 0x2B: "RotateThreadReadyQueue",
    0x2D: "ReleaseWaitThread", 0x2F: "GetThreadId", 0x30: "ReferThreadStatus", 0x32: "SleepThread",
    0x33: "WakeupThread", 0x35: "CancelWakeupThread", 0x37: "SuspendThread", 0x39: "ResumeThread",
    0x3B: "JoinThread", 0x3C: "SetupThread", 0x3D: "SetupHeap", 0x3E: "EndOfHeap",
    0x40: "CreateSema", 0x41: "DeleteSema", 0x42: "SignalSema", 0x44: "WaitSema", 0x45: "PollSema",
    0x47: "ReferSemaStatus", 0x4A: "SetOsdConfigParam", 0x4B: "GetOsdConfigParam", 0x4C: "GetGsHParam",
    0x4D: "GetGsVParam", 0x4E: "SetGsHParam", 0x4F: "SetGsVParam",
    0x64: "FlushCache", 0x70: "GsGetIMR", 0x71: "GsPutIMR", 0x73: "SetVSyncFlag", 0x74: "SetSyscall",
    0x76: "SifDmaStat", 0x77: "SifSetDma", 0x78: "SifSetDChain", 0x79: "SifSetReg", 0x7A: "SifGetReg",
    0x7B: "ExecOSD", 0x7C: "Deci2Call", 0x7D: "PSMode", 0x7E: "MachineType", 0x7F: "GetMemorySize",
}
# Interrupt-context variants use negative numbers
ISYSCALLS = {0x14: "iEnableIntc", 0x15: "iDisableIntc", 0x16: "iEnableDmac", 0x17: "iDisableDmac",
             0x18: "iSetAlarm", 0x19: "iReleaseAlarm", 0x26: "iTerminateThread", 0x2A: "iChangeThreadPriority",
             0x2C: "iRotateThreadReadyQueue", 0x2E: "iReleaseWaitThread", 0x31: "iReferThreadStatus",
             0x34: "iWakeupThread", 0x36: "iCancelWakeupThread", 0x38: "iSuspendThread",
             0x3A: "iResumeThread", 0x43: "iSignalSema", 0x46: "iPollSema", 0x48: "iReferSemaStatus",
             0x76: "isceSifDmaStat", 0x77: "isceSifSetDma", 0x78: "isceSifSetDChain"}

LIB_PATTERNS = [
    ("libpad", re.compile(r"libpad|padman|scePad", re.I)),
    ("libmc", re.compile(r"libmc|mcserv|mcman|sceMc", re.I)),
    ("libcdvd", re.compile(r"libcdvd|sceCd|cdvdfsv|CdSearchFile|CD_Init", re.I)),
    ("libgraph", re.compile(r"sceGs|libgraph", re.I)),
    ("libdma", re.compile(r"sceDma|libdma", re.I)),
    ("libvu0", re.compile(r"sceVu0", re.I)),
    ("libipu", re.compile(r"sceIpu|libipu", re.I)),
    ("libmpeg", re.compile(r"sceMpeg|libmpeg", re.I)),
    # libmpeg's MPEG-2 decoder messages (applied only to functions without FDEs, see MPEG_STRINGS_NO_EH)
    ("libmpeg", re.compile(r"MPEG ERROR|macroblock|ScalableExtens|Unknown Extension|chroma_format|"
                           r"quantizer_ma|slice_start_code|_slice[A-Z0-9]|field picture|picture sutructure|"
                           r"I picure|next picture|Error code detected\(BDEC\)|CSC handler|"
                           r"work area|image buffer needs|Too small buffer size|vertical size >|Unsupported profile")),
    ("libsdr", re.compile(r"sceSd|libsdr|sdrdrv", re.I)),
    ("libscf", re.compile(r"sceScf|libscf", re.I)),
    ("libkernl", re.compile(r"sceSif|libkernl|TTY:|sif_|SifInit|_sceSif|deci2", re.I)),
    ("libc", re.compile(r"^\(null\)$|0123456789abcdef|0123456789ABCDEF|^inf$|^nan$|Assertion|abort", re.I)),
    ("libgcc", re.compile(r"pure virtual|__builtin|bad_alloc|bad_cast|terminate|exception|type_info", re.I)),
]
MPEG_STRINGS_NO_EH = True
# Hardware register ranges (EE User's Manual) -> library, for functions without FDEs. The IPU is driven by
# both libmpeg and libipu; they are not told apart here and both get "libmpeg".
HW_REGIONS = [
    (0x10002000, 0x10002040, "libmpeg", "IPU registers"),
    (0x10007000, 0x10008000, "libmpeg", "IPU FIFO"),
    (0x1000B000, 0x1000B100, "libmpeg", "DMA ch3 (fromIPU)"),
    (0x1000B400, 0x1000B500, "libmpeg", "DMA ch4 (toIPU)"),
    (0x12000000, 0x12002000, "libgraph", "GS privileged registers"),
    (0x10008000, 0x1000F000, "libdma", "DMA controller"),
]
NAME_RE = re.compile(r"^(_?sce[A-Z][A-Za-z0-9_]+|isce[A-Z][A-Za-z0-9_]+|Sif[A-Z][A-Za-z0-9_]+)\s*[:( ]")


class Sdk:
    def __init__(self, A, log=print):
        self.A = A
        self.log = log
        self.evidence = {}  # func start -> list of evidence strings

    def note(self, f, lib, why, name=None):
        if lib and not f.lib:
            f.lib = lib
        if name and not f.name:
            f.name = name
        self.evidence.setdefault(f.start, []).append(why)

    def run(self):
        A = self.A
        self._syscalls()
        self._strings()
        self._hardware()
        # Region after the last FDE: runtime/library code compiled without exceptions
        last_fde_end = max(A.fdes.values()) if A.fdes else A.text_start
        self.runtime_start = last_fde_end
        for s, f in A.functions.items():
            if s >= last_fde_end and not f.lib:
                self.note(f, "runtime", "after last .eh_frame FDE (C/asm library region)")
        self._fill_gaps()
        self._sdk_block()
        n = sum(1 for f in A.functions.values() if f.lib)
        self.log("sdk: %d functions labelled as library/runtime (runtime region from 0x%08X)" % (
            n, self.runtime_start))
        return self

    def _syscalls(self):
        A = self.A
        for f in A.functions.values():
            if f.end - f.start > 0x20:
                continue
            ins = [A.insns[a] for a in range(f.start, f.end, 4)]
            for k, i in enumerate(ins):
                if i.kind == Insn.SYSCALL and k > 0:
                    p = ins[k - 1]
                    if p.op == 0x09 and p.rs == 0 and p.rt == 3:  # addiu v1, zero, N
                        n = p.simm
                        nm = SYSCALLS.get(n) if n >= 0 else ISYSCALLS.get(-n)
                        nm = nm or ("syscall_%s%X" % ("m" if n < 0 else "", abs(n)))
                        if any(x.word == JR_RA for x in ins[k:]):
                            self.note(f, "libkernl", "syscall stub %d" % n, nm)
                    break

    def _strings(self):
        A = self.A
        for f in A.functions.values():
            names = set()
            for to in f.refs:
                s = A.strings.get(to)
                if not s:
                    continue
                for lib, rx in LIB_PATTERNS:
                    if rx.search(s):
                        if lib == "libmpeg" and MPEG_STRINGS_NO_EH and "eh" in f.tags:
                            continue
                        if lib == "libgcc" and f.start < (max(A.fdes.values()) if A.fdes else 0) and "eh" in f.tags:
                            continue
                        self.note(f, lib, "string %r" % s[:60])
                        break
                m = NAME_RE.match(s)
                if m:
                    names.add(m.group(1))
            if len(names) == 1 and f.lib and f.lib != "game":
                n = names.pop()
                if not f.name:
                    f.name = n
                    self.evidence.setdefault(f.start, []).append("named from message string")

    def _hardware(self):
        A = self.A
        seen = set()
        for a, v in getattr(A, "hw", ()):
            f = A.func_at(a)
            if not f or "eh" in f.tags or f.lib:
                continue
            for lo, hi, lib, what in HW_REGIONS:
                if lo <= v < hi and (f.start, lib) not in seen:
                    seen.add((f.start, lib))
                    self.note(f, lib, "%s access 0x%08X" % (what, v))
                    break

    def _sdk_block(self):
        """Unlabelled functions without FDEs in the run of library code -> "sdk" (library unknown)."""
        A = self.A
        order = sorted(A.functions)
        libs = [k for k, s in enumerate(order) if A.functions[s].lib not in (None, "runtime", "sdk")
                and "eh" not in A.functions[s].tags]
        if not libs:
            self.sdk_block = None
            return
        k = libs[0]
        while k > 0 and "eh" not in A.functions[order[k - 1]].tags:
            k -= 1
        self.sdk_block = (order[k], self.runtime_start)
        for s in order[k:]:
            f = A.functions[s]
            if s >= self.runtime_start:
                break
            if not f.lib and "eh" not in f.tags:
                self.note(f, "sdk", "no FDE, inside the SDK block (library unknown)")
        # Functions WITH FDEs inside the block are the g++ runtime (libgcc/libstdc++: RTTI, new/delete,
        # exception handling) when their run contains a recognised runtime function.
        block = [A.functions[s] for s in order[k:] if s < self.runtime_start]
        run = []
        for f in block + [None]:
            if f is not None and "eh" in f.tags:
                run.append(f)
                continue
            if any(g.lib == "libgcc" or (g.name or "").startswith(("__rtti", "__tf", "bad_", "type_info"))
                   for g in run):
                for g in run:
                    if not g.lib:
                        self.note(g, "libgcc", "FDE function in the SDK block next to the g++ runtime")
            run = []

    def _fill_gaps(self):
        A = self.A
        order = sorted(A.functions)
        labelled = [(k, A.functions[s].lib) for k, s in enumerate(order) if A.functions[s].lib not in (None, "runtime")]
        for (k1, l1), (k2, l2) in zip(labelled, labelled[1:]):
            if l1 != l2 or k2 - k1 > 40:
                continue
            gap = [A.functions[order[k]] for k in range(k1 + 1, k2)]
            if any("eh" in g.tags for g in gap):
                continue
            for g in gap:
                if g.lib in (None, "runtime"):
                    g.lib = None
                    self.note(g, l1, "between two %s functions (link order)" % l1)

    def summary_lines(self):
        out = ["runtime       library region (no .eh_frame) from 0x%08X" % self.runtime_start]
        if getattr(self, "sdk_block", None):
            out.append("sdk block     0x%08X-0x%08X (functions without FDEs linked before the runtime)" % self.sdk_block)
        return out

    def write(self, W):
        A = self.A
        with W.open("sdk_functions.tsv") as o:
            o.write("start\tend\tlib\tname\tevidence\n")
            for s in sorted(A.functions):
                f = A.functions[s]
                if not f.lib:
                    continue
                o.write("%08X\t%08X\t%s\t%s\t%s\n" % (s, f.end, f.lib, f.label(),
                                                     " | ".join(self.evidence.get(s, []))[:300]))
