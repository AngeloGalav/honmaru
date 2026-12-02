// Program summary after import/analysis: language, memory blocks, function counts.
// Args: <out file>
//@category T4R
import ghidra.app.script.GhidraScript;
import ghidra.program.model.listing.Function;
import ghidra.program.model.mem.MemoryBlock;
import java.io.PrintWriter;

public class T4Summary extends GhidraScript {
    @Override
    public void run() throws Exception {
        try (PrintWriter out = new PrintWriter(getScriptArgs()[0])) {
            out.println("program  " + currentProgram.getName() + "  language " + currentProgram.getLanguageID()
                    + "  compiler " + currentProgram.getCompilerSpec().getCompilerSpecID());
            for (MemoryBlock b : currentProgram.getMemory().getBlocks())
                out.println("block    " + b.getName() + " " + b.getStart() + "-" + b.getEnd() + (b.isExecute() ? " x" : ""));
            int n = 0, named = 0;
            for (Function f : currentProgram.getFunctionManager().getFunctions(true)) {
                n++;
                if (!f.getName().startsWith("FUN_") && !f.getName().startsWith("fn_")) named++;
            }
            out.println("functions " + n + " (" + named + " with names)");
        }
    }
}
