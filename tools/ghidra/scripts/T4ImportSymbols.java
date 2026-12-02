// Pre-analysis: create the toolkit's functions (build/re/functions.tsv) with their names, tag library code
// with a plate comment, and add the toolkit's data labels (build/re/symbols.txt, kind "l").
// Args: <functions.tsv> <symbols.txt>
//@category T4R
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.listing.Function;
import ghidra.program.model.symbol.SourceType;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.List;

public class T4ImportSymbols extends GhidraScript {
    @Override
    public void run() throws Exception {
        String[] args = getScriptArgs();
        int funcs = 0, labels = 0;
        List<String> rows = Files.readAllLines(Path.of(args[0]));
        for (String row : rows.subList(1, rows.size())) {
            String[] c = row.split("\t", -1); // start end size name lib ncallers ncalls tags
            if (c.length < 5) continue;
            Address a = toAddr(Long.parseLong(c[0], 16));
            disassemble(a);
            Function f = getFunctionAt(a);
            if (f == null) f = createFunction(a, c[3]);
            else f.setName(c[3], SourceType.IMPORTED);
            if (f == null) continue;
            if (!c[4].isEmpty()) setPlateComment(a, "library: " + c[4] + " (tools/re)");
            funcs++;
        }
        if (args.length > 1) {
            for (String line : Files.readAllLines(Path.of(args[1]))) {
                String[] p = line.trim().split("\\s+");
                if (p.length < 3 || !p[2].equals("l")) continue;
                createLabel(toAddr(Long.decode(p[1])), p[0], true, SourceType.IMPORTED);
                labels++;
            }
        }
        println("T4R: " + funcs + " functions, " + labels + " labels imported");
    }
}
