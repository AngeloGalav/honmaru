// Print Ghidra's decompilation of functions to a file. A reading aid: the output is decompiler output and is
// never committed or copied into the repository (AGENTS.md rule 1).
// Args: <out file> <addr|name>...
//@category T4R
import ghidra.app.decompiler.DecompInterface;
import ghidra.app.decompiler.DecompileResults;
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.listing.Function;
import java.io.PrintWriter;

public class T4Decompile extends GhidraScript {
    @Override
    public void run() throws Exception {
        String[] args = getScriptArgs();
        DecompInterface ifc = new DecompInterface();
        ifc.openProgram(currentProgram);
        try (PrintWriter out = new PrintWriter(args[0])) {
            for (int i = 1; i < args.length; i++) {
                Address a = T4Target.resolve(currentProgram, args[i]);
                Function f = a == null ? null : getFunctionContaining(a);
                if (f == null) { out.println("// " + args[i] + ": no function there\n"); continue; }
                out.println("// " + f.getName() + " @ " + f.getEntryPoint() + " - " + f.getBody().getMaxAddress());
                DecompileResults r = ifc.decompileFunction(f, 120, monitor);
                out.println(r.decompileCompleted() ? r.getDecompiledFunction().getC() : "// failed: " + r.getErrorMessage());
            }
        }
        ifc.dispose();
    }
}
