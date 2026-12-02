// References to addresses, and the callers and callees of the function at each one. Written to a file.
// Args: <out file> <addr|name>...
//@category T4R
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.listing.Function;
import ghidra.program.model.symbol.Reference;
import java.io.PrintWriter;
import java.util.TreeSet;

public class T4Xrefs extends GhidraScript {
    private String where(Address a) {
        Function f = getFunctionContaining(a);
        return a + (f != null ? " in " + f.getName() : "");
    }

    @Override
    public void run() throws Exception {
        String[] args = getScriptArgs();
        try (PrintWriter out = new PrintWriter(args[0])) {
            for (int i = 1; i < args.length; i++) {
                Address a = T4Target.resolve(currentProgram, args[i]);
                if (a == null) { out.println(args[i] + ": unknown\n"); continue; }
                out.println("== " + args[i] + " (" + a + ")");
                for (Reference r : getReferencesTo(a)) out.println("  ref  " + r.getReferenceType() + " from " + where(r.getFromAddress()));
                Function f = getFunctionAt(a);
                if (f != null) {
                    TreeSet<String> s = new TreeSet<>();
                    for (Function c : f.getCallingFunctions(monitor)) s.add(c.getEntryPoint() + " " + c.getName());
                    for (String c : s) out.println("  caller " + c);
                    s.clear();
                    for (Function c : f.getCalledFunctions(monitor)) s.add(c.getEntryPoint() + " " + c.getName());
                    for (String c : s) out.println("  callee " + c);
                }
                out.println();
            }
        }
    }
}
