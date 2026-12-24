// Used by `symbols.py listing`: gives a fresh Ghidra program our names, types and signatures and writes
// what its decompiler prints, function by function, as JSON.  Arguments: table, output file, first address, last address.
// Locals are named by storage and place of first use, which Ghidra derives from the code alone.

import java.io.*;
import java.nio.charset.StandardCharsets;
import java.util.*;

import com.google.gson.*;

import ghidra.app.cmd.function.ApplyFunctionSignatureCmd;
import ghidra.app.decompiler.*;
import ghidra.app.script.GhidraScript;
import ghidra.app.util.cparser.C.CParser;
import ghidra.program.model.address.Address;
import ghidra.program.model.data.*;
import ghidra.program.model.data.DataUtilities.ClearDataMode;
import ghidra.program.model.listing.*;
import ghidra.program.model.mem.MemoryBlock;
import ghidra.program.model.pcode.*;
import ghidra.program.model.symbol.*;

public class ListProgram extends GhidraScript {
    private final JsonArray problems = new JsonArray();

    private static String text(JsonObject object, String key) {
        return object.has(key) ? object.get(key).getAsString() : null;
    }

    private Address at(JsonObject object) {
        return toAddr(Long.parseLong(text(object, "address").substring(2), 16));
    }

    private void problem(String what, Exception error) {
        problems.add(what + ": " + error);
    }

    private void parseTypes(JsonArray types) {
        StringBuilder source = new StringBuilder();
        for (JsonElement element : types) {
            JsonObject type = element.getAsJsonObject();
            if (text(type, "kind").equals("struct"))
                source.append("typedef struct ").append(text(type, "name")).append(' ').append(text(type, "name")).append(";\n");
        }
        for (JsonElement element : types)
            source.append(text(element.getAsJsonObject(), "c")).append('\n');
        try {
            new CParser(currentProgram.getDataTypeManager(), true, null).parse(source.toString());
        } catch (Exception error) {
            problem("types", error);
        }
    }

    /** The type written in C, taken from the declaration of a variable. */
    private DataType parseType(String type) throws Exception {
        int bracket = type.indexOf('[');
        String declaration = bracket < 0 ? type + " declared_value;"
            : type.substring(0, bracket) + " declared_value" + type.substring(bracket) + ";";
        CParser parser = new CParser(currentProgram.getDataTypeManager(), false, null);
        parser.parse("struct DeclaredValue { " + declaration + " };");
        Structure holder = (Structure) parser.getComposites().get("DeclaredValue");
        return holder.getComponent(0).getDataType();
    }

    private void nameFunction(JsonObject row) {
        Address address = at(row);
        try {
            Function function = getFunctionAt(address);
            if (function == null) {
                disassemble(address);
                Function around = getFunctionContaining(address);
                if (around != null) {
                    around.setBody(around.getBody().intersectRange(around.getEntryPoint(), address.subtract(1)));
                }
                function = createFunction(address, null);
            }
            if (function == null)
                throw new IOException("no function can be made here");
            String signature = text(row, "signature");
            if (signature != null) {
                CParser parser = new CParser(currentProgram.getDataTypeManager(), false, null);
                parser.parse(signature.replace("__thiscall ", "") + ";");
                FunctionDefinition definition = (FunctionDefinition) parser.getFunctions().values().iterator().next();
                new ApplyFunctionSignatureCmd(address, definition, SourceType.USER_DEFINED).applyTo(currentProgram, monitor);
                if (signature.contains("__thiscall"))
                    passFirstInEcx(function, definition);
                else if (!signature.contains("__stdcall"))
                    function.setCallingConvention("__cdecl");
            }
            if (row.has("variable_types"))
                placeLocals(function, row.getAsJsonObject("variable_types"));
            if (row.has("name")) {
                function.setName(text(row, "name"), SourceType.USER_DEFINED);
                describeCompilerHelper(function, text(row, "name"));
            }
        } catch (Exception error) {
            problem(text(row, "address"), error);
        }
    }

    /** zword and Ghidra count stack slots from the same place, the stack pointer at entry. */
    private void placeLocals(Function function, JsonObject variables) throws Exception {
        for (Map.Entry<String, JsonElement> variable : variables.entrySet()) {
            if (!variable.getKey().startsWith("esp-0x"))
                continue;
            int offset = -Integer.parseInt(variable.getKey().substring(6), 16);
            JsonArray nameAndType = variable.getValue().getAsJsonArray();
            function.addLocalVariable(new LocalVariableImpl(nameAndType.get(0).getAsString(),
                parseType(nameAndType.get(1).getAsString()), offset, currentProgram), SourceType.USER_DEFINED);
        }
    }

    /** Two functions the compiler calls with a convention of their own. */
    private void describeCompilerHelper(Function function, String name) throws Exception {
        if (name.equals("crt_chkstk")) { // size in EAX, moves the stack pointer
            function.setCallFixup("alloca_probe");
        } else if (name.equals("crt_ftol") || name.equals("crt_sqrt")) { // value on the x87 stack
            boolean toInteger = name.equals("crt_ftol");
            function.updateFunction("__cdecl",
                new ReturnParameterImpl(toInteger ? IntegerDataType.dataType : Float10DataType.dataType,
                    new VariableStorage(currentProgram, currentProgram.getRegister(toInteger ? "EAX" : "ST0")), currentProgram),
                List.of(new ParameterImpl("value", Float10DataType.dataType,
                    new VariableStorage(currentProgram, currentProgram.getRegister("ST0")), currentProgram)),
                Function.FunctionUpdateType.CUSTOM_STORAGE, true, SourceType.USER_DEFINED);
        }
    }

    /** Ghidra would add a parameter of its own to a __thiscall function; ours already names the object. */
    private void passFirstInEcx(Function function, FunctionDefinition definition) throws Exception {
        List<Variable> parameters = new ArrayList<>();
        int offset = 4;
        for (ParameterDefinition parameter : definition.getArguments()) {
            VariableStorage storage;
            if (parameters.isEmpty()) {
                storage = new VariableStorage(currentProgram, currentProgram.getRegister("ECX"));
            } else {
                storage = new VariableStorage(currentProgram, offset, parameter.getLength());
                offset += Math.max(4, parameter.getLength());
            }
            parameters.add(new ParameterImpl(parameter.getName(), parameter.getDataType(), storage, currentProgram));
        }
        DataType result = definition.getReturnType();
        VariableStorage storage = result.isEquivalent(VoidDataType.dataType) ? VariableStorage.VOID_STORAGE
            : new VariableStorage(currentProgram, currentProgram.getRegister("EAX"));
        function.updateFunction("__thiscall", new ReturnParameterImpl(result, storage, currentProgram), parameters,
            Function.FunctionUpdateType.CUSTOM_STORAGE, true, SourceType.USER_DEFINED);
    }

    /** Texts are in writable memory; declared constant, the decompiler prints them in place of an address. */
    private void markTexts(Set<Long> named) throws Exception {
        for (Address address : currentProgram.getReferenceManager().getReferenceDestinationIterator(currentProgram.getMinAddress(), true)) {
            MemoryBlock block = getMemoryBlock(address);
            if (named.contains(address.getOffset()) || block == null || block.isExecute() || !block.isInitialized() || !block.isWrite())
                continue;
            Data data = getDataContaining(address);
            if (data != null && data.isDefined() && !data.getAddress().equals(address))
                continue;
            if (data == null || !data.isDefined()) {
                int length = 0;
                while (block.contains(address.add(length)) && getByte(address.add(length)) >= 0x20)
                    ++length;
                boolean pushed = false;
                for (Reference reference : getReferencesTo(address))
                    pushed |= reference.getReferenceType() == RefType.DATA || reference.getReferenceType() == RefType.PARAM;
                if (length == 0 || !pushed || getByte(address.add(length)) != 0)
                    continue;
                clearListing(address, address.add(length));
                data = createAsciiString(address);
            }
            if (data.hasStringValue())
                MutabilitySettingsDefinition.DEF.setChoice(data, MutabilitySettingsDefinition.CONSTANT);
        }
    }

    private void nameGlobal(JsonObject row) {
        Address address = at(row);
        try {
            if (row.has("type"))
                DataUtilities.createData(currentProgram, address, parseType(text(row, "type")), -1, ClearDataMode.CLEAR_ALL_CONFLICT_DATA);
            if (row.has("name"))
                createLabel(address, text(row, "name"), true, SourceType.USER_DEFINED);
        } catch (Exception error) {
            problem(text(row, "address"), error);
        }
    }

    private static String key(HighSymbol symbol) {
        Address first = symbol.getPCAddress();
        String storage = symbol.getStorage().toString().replaceAll(":\\d+$", "").replace("HASH:00000000", "value");
        return first == null ? storage : storage + "@" + Long.toHexString(first.getOffset());
    }

    private List<HighSymbol> locals(HighFunction high) {
        List<HighSymbol> found = new ArrayList<>();
        for (Iterator<HighSymbol> symbols = high.getLocalSymbolMap().getSymbols(); symbols.hasNext();) {
            HighSymbol symbol = symbols.next();
            if (!symbol.isParameter())
                found.add(symbol);
        }
        found.sort(Comparator.comparing((HighSymbol symbol) -> symbol.getName().length()).thenComparing(HighSymbol::getName));
        return found;
    }

    @Override
    protected void run() throws Exception {
        String[] arguments = getScriptArgs();
        JsonObject table;
        try (Reader reader = new InputStreamReader(new FileInputStream(arguments[0]), StandardCharsets.UTF_8)) {
            table = JsonParser.parseReader(reader).getAsJsonObject();
        }
        long first = Long.decode(arguments[2]), last = Long.decode(arguments[3]);
        parseTypes(table.getAsJsonArray("types"));
        Map<Long, JsonObject> names = new HashMap<>();
        for (JsonElement row : table.getAsJsonArray("functions")) {
            nameFunction(row.getAsJsonObject());
            if (row.getAsJsonObject().has("listing_names"))
                names.put(at(row.getAsJsonObject()).getOffset(), row.getAsJsonObject().getAsJsonObject("listing_names"));
        }
        for (JsonElement row : table.getAsJsonArray("globals"))
            nameGlobal(row.getAsJsonObject());
        Set<Long> named = new HashSet<>();
        for (JsonElement row : table.getAsJsonArray("globals"))
            if (row.getAsJsonObject().has("type"))
                named.add(at(row.getAsJsonObject()).getOffset());
        markTexts(named);

        DecompInterface decompiler = new DecompInterface();
        DecompileOptions options = new DecompileOptions();
        options.setMaxWidth(120);
        decompiler.setOptions(options);
        decompiler.openProgram(currentProgram);
        JsonObject result = new JsonObject();
        for (Function function : currentProgram.getFunctionManager().getFunctions(toAddr(first), true)) {
            long address = function.getEntryPoint().getOffset();
            if (address > last)
                break;
            DecompileResults decompiled = decompiler.decompileFunction(function, 120, monitor);
            if (!decompiled.decompileCompleted()) {
                problems.add(function.getName() + ": " + decompiled.getErrorMessage());
                continue;
            }
            JsonObject own = names.get(address);
            Map<String, String> shown = new HashMap<>();
            Map<String, Integer> uses = new HashMap<>();
            JsonArray locals = new JsonArray();
            for (HighSymbol symbol : locals(decompiled.getHighFunction())) {
                String key = key(symbol);
                int use = uses.merge(key, 1, Integer::sum);
                if (use > 1)
                    key += "#" + use;
                String name = own == null ? null : text(own, key);
                JsonObject local = new JsonObject();
                local.addProperty("key", key);
                local.addProperty("shown", symbol.getName());
                local.addProperty("type", symbol.getDataType().getDisplayName());
                locals.add(local);
                if (name != null)
                    shown.put(symbol.getName(), name);
            }
            JsonObject row = new JsonObject();
            row.addProperty("name", function.getName());
            row.addProperty("c", rename(decompiled.getCCodeMarkup(), shown));
            row.add("locals", locals);
            result.add("0x" + Long.toHexString(address), row);
        }
        JsonObject output = new JsonObject();
        output.add("functions", result);
        output.add("problems", problems);
        try (Writer writer = new OutputStreamWriter(new FileOutputStream(arguments[1]), StandardCharsets.UTF_8)) {
            new GsonBuilder().disableHtmlEscaping().create().toJson(output, writer);
        }
    }

    /** The printed text with our names for the variables.  Works on tokens, so no text is replaced by accident. */
    private static String rename(ClangTokenGroup markup, Map<String, String> shown) {
        List<ClangNode> tokens = new ArrayList<>();
        markup.flatten(tokens);
        StringBuilder text = new StringBuilder();
        for (ClangNode node : tokens) {
            ClangToken token = (ClangToken) node;
            if (token instanceof ClangBreak) {
                text.append('\n').append(" ".repeat(((ClangBreak) token).getIndent()));
            } else {
                String word = token.getText();
                text.append(token instanceof ClangVariableToken ? shown.getOrDefault(word, word) : word);
            }
        }
        return text.toString();
    }
}
