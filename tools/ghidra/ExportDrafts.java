// Decompile every function of the current program into one C file.
// @category esp32c6-wifi-decomp
import java.io.File;
import java.io.PrintWriter;

import ghidra.app.decompiler.DecompInterface;
import ghidra.app.decompiler.DecompileOptions;
import ghidra.app.decompiler.DecompileResults;
import ghidra.app.script.GhidraScript;
import ghidra.program.model.listing.Function;
import ghidra.program.model.mem.MemoryBlock;

public class ExportDrafts extends GhidraScript {
    @Override
    public void run() throws Exception {
        String[] args = getScriptArgs();
        File output = new File(args[0]);
        output.getParentFile().mkdirs();

        DecompInterface decompiler = new DecompInterface();
        decompiler.setOptions(new DecompileOptions());
        decompiler.openProgram(currentProgram);

        try (PrintWriter writer = new PrintWriter(output)) {
            writer.println("/* Ghidra draft of " + currentProgram.getName() + ". Not matching code. */");
            for (Function function : currentProgram.getFunctionManager().getFunctions(true)) {
                if (function.isExternal() || function.isThunk()) {
                    continue;
                }
                MemoryBlock block = currentProgram.getMemory().getBlock(function.getEntryPoint());
                writer.println();
                writer.println("/* " + function.getName() + " in " + (block == null ? "?" : block.getName()) +
                               ", " + function.getBody().getNumAddresses() + " bytes */");
                DecompileResults results = decompiler.decompileFunction(function, 60, monitor);
                if (results.decompileCompleted()) {
                    writer.println(results.getDecompiledFunction().getC().trim());
                } else {
                    writer.println("/* decompilation failed: " + results.getErrorMessage() + " */");
                }
            }
        }
        decompiler.dispose();
    }
}
