// Shared helper: resolve "0x1A2B30", "1A2B30" or a symbol name to an address.
import ghidra.program.model.address.Address;
import ghidra.program.model.listing.Program;
import ghidra.program.model.symbol.Symbol;

public final class T4Target {
    private T4Target() {}

    public static Address resolve(Program p, String t) {
        String h = t.startsWith("0x") || t.startsWith("0X") ? t.substring(2) : t;
        if (h.matches("[0-9a-fA-F]{5,8}")) return p.getAddressFactory().getDefaultAddressSpace().getAddress(Long.parseLong(h, 16));
        for (Symbol s : p.getSymbolTable().getSymbols(t)) return s.getAddress();
        return null;
    }
}
