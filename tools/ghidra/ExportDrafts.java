// Decompile every function of the current program into one C file.
// @category esp32c6-wifi-decomp
import java.io.File;
import java.io.FileInputStream;
import java.io.PrintWriter;
import java.util.ArrayList;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;
import java.nio.file.Files;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

import com.google.gson.GsonBuilder;

import ghidra.app.cmd.function.ApplyFunctionSignatureCmd;
import ghidra.app.decompiler.DecompInterface;
import ghidra.app.decompiler.DecompileOptions;
import ghidra.app.decompiler.DecompileResults;
import ghidra.app.script.GhidraScript;
import ghidra.app.util.cparser.C.CParser;
import ghidra.program.model.data.DataType;
import ghidra.program.model.data.Composite;
import ghidra.program.model.data.FunctionDefinition;
import ghidra.program.model.data.TypeDef;
import ghidra.program.model.listing.Function;
import ghidra.program.model.mem.MemoryBlock;
import ghidra.program.model.symbol.ExternalLocation;
import ghidra.program.model.symbol.SourceType;
import ghidra.program.model.symbol.Symbol;

public class ExportDrafts extends GhidraScript {
    private Map<String, Integer> typeSizes = new LinkedHashMap<>();

    private Map<String, String> applyTypes(File header) throws Exception {
        Map<String, String> applied = new LinkedHashMap<>();
        if (!header.isFile()) {
            return applied;
        }
        CParser parser = new CParser(currentProgram.getDataTypeManager());
        try (FileInputStream input = new FileInputStream(header)) {
            parser.parse(input);
        }
        if (!parser.didParseSucceed()) {
            throw new Exception(parser.getParseMessages());
        }
        for (Map.Entry<String, DataType> entry : parser.getComposites().entrySet()) {
            if (!(entry.getValue() instanceof Composite) || !((Composite) entry.getValue()).isNotYetDefined()) {
                typeSizes.put(entry.getKey(), entry.getValue().getLength());
            }
        }
        Map<String, DataType> globals = new LinkedHashMap<>();
        Matcher declarations = Pattern.compile("(?m)^extern\\s+([^;{}()]+);").matcher(Files.readString(header.toPath()));
        while (declarations.find()) {
            String declaration = declarations.group(1);
            Matcher variable = Pattern.compile("\\b([A-Za-z_]\\w*)\\s*(?:\\[[^\\]]*\\]\\s*)*$").matcher(declaration);
            if (variable.find()) {
                String name = variable.group(1);
                String alias = "draft_global_" + name;
                parser.parse("typedef " + declaration.substring(0, variable.start(1)) + alias +
                             declaration.substring(variable.end(1)) + ";");
                DataType type = parser.getTypes().get(alias);
                globals.put(name, type instanceof TypeDef ? ((TypeDef) type).getDataType() : type);
            }
        }
        for (Symbol symbol : currentProgram.getSymbolTable().getAllSymbols(true)) {
            DataType signature = parser.getFunctions().get(symbol.getName());
            Function function = currentProgram.getFunctionManager().getFunctionAt(symbol.getAddress());
            if (signature instanceof FunctionDefinition && function != null) {
                ApplyFunctionSignatureCmd command = new ApplyFunctionSignatureCmd(
                    function.getEntryPoint(), (FunctionDefinition) signature, SourceType.USER_DEFINED);
                if (!command.applyTo(currentProgram, monitor)) {
                    throw new Exception(command.getStatusMsg());
                }
                applied.put(symbol.getName(), signature.toString());
                continue;
            }
            DataType type = globals.get(symbol.getName());
            if (type == null || type instanceof FunctionDefinition) {
                continue;
            }
            ExternalLocation external = currentProgram.getExternalManager().getExternalLocation(symbol);
            if (external != null && !external.isFunction()) {
                external.setDataType(type);
                applied.put(symbol.getName(), type.toString());
            } else {
                MemoryBlock block = currentProgram.getMemory().getBlock(symbol.getAddress());
                if (block != null && !block.getName().equals("EXTERNAL") && type.getLength() > 0 &&
                    block.contains(symbol.getAddress().add(type.getLength() - 1))) {
                    clearListing(symbol.getAddress(), symbol.getAddress().add(type.getLength() - 1));
                    createData(symbol.getAddress(), type);
                    applied.put(symbol.getName(), type.toString());
                }
            }
        }
        return applied;
    }

    @Override
    public void run() throws Exception {
        String[] args = getScriptArgs();
        File original = new File(currentProgram.getExecutablePath());
        String library = original.getParentFile().getName();
        String name = original.getName().replaceFirst("\\.o$", "");
        File output = new File(new File(args[0], library), name + ".c");
        output.getParentFile().mkdirs();
        File header = new File(args[1], library + ".h");
        Map<String, String> applied = applyTypes(header);
        List<Map<String, Object>> evidence = new ArrayList<>();

        DecompInterface decompiler = new DecompInterface();
        decompiler.setOptions(new DecompileOptions());
        decompiler.openProgram(currentProgram);

        try (PrintWriter writer = new PrintWriter(output)) {
            writer.println("/* Ghidra draft of " + currentProgram.getName() + ". Not matching code. */");
            for (Function function : currentProgram.getFunctionManager().getFunctions(true)) {
                if (function.isExternal()) {
                    continue;
                }
                MemoryBlock block = currentProgram.getMemory().getBlock(function.getEntryPoint());
                writer.println();
                writer.println("/* " + function.getName() + " in " + (block == null ? "?" : block.getName()) +
                               ", " + function.getBody().getNumAddresses() + " bytes */");
                DecompileResults results = decompiler.decompileFunction(function, 60, monitor);
                Map<String, Object> record = new LinkedHashMap<>();
                record.put("function", function.getName());
                record.put("address", function.getEntryPoint().toString());
                record.put("section", block == null ? null : block.getName());
                record.put("bytes", function.getBody().getNumAddresses());
                record.put("signature", function.getSignature().toString());
                record.put("thunk", function.isThunk());
                if (results.decompileCompleted()) {
                    record.put("inferred_signature", results.getDecompiledFunction().getSignature());
                }
                record.put("completed", results.decompileCompleted());
                record.put("error", results.getErrorMessage());
                evidence.add(record);
                if (results.decompileCompleted()) {
                    writer.println(results.getDecompiledFunction().getC().trim());
                } else {
                    writer.println("/* decompilation failed: " + results.getErrorMessage() + " */");
                }
            }
        }
        decompiler.dispose();
        Map<String, Object> report = new LinkedHashMap<>();
        report.put("object", library + "/" + name);
        report.put("types", header.isFile() ? header.getAbsolutePath() : null);
        report.put("applied_types", applied);
        report.put("type_sizes", typeSizes);
        report.put("functions", evidence);
        try (PrintWriter writer = new PrintWriter(new File(output.getParentFile(), name + ".json"))) {
            writer.println(new GsonBuilder().setPrettyPrinting().create().toJson(report));
        }
    }
}
