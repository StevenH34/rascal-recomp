// Establish the PS-EXE context that Raw Binary import cannot infer, seed the
// recompiler's function starts, and name the BIOS call stubs.
// Run as a -preScript so analysis starts from this state.
//
// usage: RascalImportSetup.java [seeds/ghidra_funcs.txt]
//@category PSXRecomp

import java.io.File;
import java.math.BigInteger;
import java.nio.file.Files;
import java.util.HashMap;
import java.util.Map;

import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.lang.Register;
import ghidra.program.model.listing.Function;
import ghidra.program.model.mem.Memory;
import ghidra.program.model.symbol.SourceType;

public class RascalImportSetup extends GhidraScript {
    private static final long ENTRY_POINT = 0x80078E58L;
    // The PS-EXE header leaves gp at 0; the startup code at 0x80078ED8 sets it:
    //   lui gp, 0x800A / addiu gp, gp, -0x5608
    private static final String INITIAL_GP = "8009A9F8";
    // End of the EXE image (load_address + text_size) through the end of the
    // 2 MB of main RAM. Startup zeroes 0x8009AD50..0x801C3468 as BSS; the rest
    // is heap and stack. Mapping it lets references to globals resolve.
    private static final long RAM_TAIL_START = 0x8009B000L;
    private static final long RAM_END = 0x80200000L;
    private static final long SCRATCHPAD_START = 0x1F800000L;
    private static final long SCRATCHPAD_SIZE = 0x400L;

    private static final int LI_T2_A0 = 0x240A00A0;
    private static final int LI_T2_B0 = 0x240A00B0;
    private static final int LI_T2_C0 = 0x240A00C0;
    private static final int JR_T2 = 0x01400008;
    private static final int LI_T1_PREFIX = 0x2409;

    // Names follow the psx-spx BIOS function reference. Only the functions
    // SLUS-00542 actually has stubs for are listed; others fall back to A_xx.
    private static final Map<String, String> BIOS_NAMES = new HashMap<>();
    static {
        BIOS_NAMES.put("A13", "setjmp");
        BIOS_NAMES.put("A15", "strcat");
        BIOS_NAMES.put("A17", "strcmp");
        BIOS_NAMES.put("A18", "strncmp");
        BIOS_NAMES.put("A19", "strcpy");
        BIOS_NAMES.put("A1B", "strlen");
        BIOS_NAMES.put("A28", "bzero");
        BIOS_NAMES.put("A2A", "memcpy");
        BIOS_NAMES.put("A2B", "memset");
        BIOS_NAMES.put("A2E", "memchr");
        BIOS_NAMES.put("A2F", "rand");
        BIOS_NAMES.put("A30", "srand");
        BIOS_NAMES.put("A33", "malloc");
        BIOS_NAMES.put("A34", "free");
        BIOS_NAMES.put("A39", "InitHeap");
        BIOS_NAMES.put("A3F", "printf");
        BIOS_NAMES.put("A42", "Load");
        BIOS_NAMES.put("A43", "Exec");
        BIOS_NAMES.put("A44", "FlushCache");
        BIOS_NAMES.put("A49", "GPU_cw");
        BIOS_NAMES.put("A70", "_bu_init");
        BIOS_NAMES.put("A71", "_96_init");
        BIOS_NAMES.put("A72", "_96_remove");
        BIOS_NAMES.put("AAB", "_card_info");
        BIOS_NAMES.put("AAC", "_card_load");
        BIOS_NAMES.put("B07", "DeliverEvent");
        BIOS_NAMES.put("B08", "OpenEvent");
        BIOS_NAMES.put("B09", "CloseEvent");
        BIOS_NAMES.put("B0A", "WaitEvent");
        BIOS_NAMES.put("B0B", "TestEvent");
        BIOS_NAMES.put("B0C", "EnableEvent");
        BIOS_NAMES.put("B12", "InitPad");
        BIOS_NAMES.put("B13", "StartPad");
        BIOS_NAMES.put("B14", "StopPad");
        BIOS_NAMES.put("B15", "OutdatedPadInitAndStart");
        BIOS_NAMES.put("B16", "OutdatedPadGetButtons");
        BIOS_NAMES.put("B17", "ReturnFromException");
        BIOS_NAMES.put("B18", "SetDefaultExitFromException");
        BIOS_NAMES.put("B19", "SetCustomExitFromException");
        BIOS_NAMES.put("B32", "FileOpen");
        BIOS_NAMES.put("B34", "FileRead");
        BIOS_NAMES.put("B35", "FileWrite");
        BIOS_NAMES.put("B36", "FileClose");
        BIOS_NAMES.put("B3F", "puts");
        BIOS_NAMES.put("B41", "FormatDevice");
        BIOS_NAMES.put("B42", "firstfile");
        BIOS_NAMES.put("B43", "nextfile");
        BIOS_NAMES.put("B45", "FileDelete");
        BIOS_NAMES.put("B4A", "InitCard");
        BIOS_NAMES.put("B4B", "StartCard");
        BIOS_NAMES.put("B4C", "StopCard");
        BIOS_NAMES.put("B4E", "_card_write");
        BIOS_NAMES.put("B50", "_new_card");
        BIOS_NAMES.put("B5B", "ChangeClearPad");
        BIOS_NAMES.put("C02", "SysEnqIntRP");
        BIOS_NAMES.put("C03", "SysDeqIntRP");
        BIOS_NAMES.put("C0A", "ChangeClearRCnt");
    }

    @Override
    public void run() throws Exception {
        mapRemainingMemory();
        setGlobalPointer();

        Address entry = toAddr(ENTRY_POINT);
        defineFunction(entry, "entry");
        currentProgram.getSymbolTable().addExternalEntryPoint(entry);

        String[] args = getScriptArgs();
        if (args.length > 0) {
            seedFunctions(new File(args[0]));
        }
        labelBiosStubs();
    }

    private void mapRemainingMemory() throws Exception {
        Memory memory = currentProgram.getMemory();
        if (memory.getBlock(toAddr(RAM_TAIL_START)) == null) {
            memory.createUninitializedBlock(
                "ram_bss", toAddr(RAM_TAIL_START), RAM_END - RAM_TAIL_START, false)
                .setWrite(true);
        }
        if (memory.getBlock(toAddr(SCRATCHPAD_START)) == null) {
            memory.createUninitializedBlock(
                "scratchpad", toAddr(SCRATCHPAD_START), SCRATCHPAD_SIZE, false)
                .setWrite(true);
        }
    }

    private void setGlobalPointer() throws Exception {
        Register gp = currentProgram.getRegister("gp");
        if (gp == null) {
            throw new IllegalStateException("MIPS gp register is unavailable");
        }
        currentProgram.getProgramContext().setValue(
            gp,
            currentProgram.getMinAddress(),
            currentProgram.getMaxAddress(),
            new BigInteger(INITIAL_GP, 16));
    }

    private Function defineFunction(Address address, String name) throws Exception {
        disassemble(address);
        Function function = getFunctionAt(address);
        if (function == null) {
            function = createFunction(address, name);
        }
        else if (name != null) {
            function.setName(name, SourceType.USER_DEFINED);
        }
        return function;
    }

    private void seedFunctions(File seeds) throws Exception {
        int seeded = 0;
        for (String line : Files.readAllLines(seeds.toPath())) {
            line = line.trim();
            if (!line.startsWith("0x")) {
                continue;
            }
            Address address = toAddr(Long.parseLong(line.substring(2), 16));
            if (currentProgram.getMemory().contains(address)) {
                defineFunction(address, null);
                seeded++;
            }
        }
        println("Seeded " + seeded + " function starts from " + seeds);
    }

    private int readWord(Address address) throws Exception {
        return currentProgram.getMemory().getInt(address);
    }

    private void labelBiosStubs() throws Exception {
        int labelled = 0;
        Address start = toAddr(0x80010000L);
        Address end = toAddr(RAM_TAIL_START - 12);
        for (Address at = start; at.compareTo(end) <= 0; at = at.add(4)) {
            int table = readWord(at);
            if (table != LI_T2_A0 && table != LI_T2_B0 && table != LI_T2_C0) {
                continue;
            }
            if (readWord(at.add(4)) != JR_T2 ||
                (readWord(at.add(8)) >>> 16) != LI_T1_PREFIX) {
                continue;
            }
            String key = String.format(
                "%c%02X", (char) ('A' + ((table & 0xF0) >> 4) - 0xA),
                readWord(at.add(8)) & 0xFFFF);
            String name = BIOS_NAMES.getOrDefault(key, key.charAt(0) + "_" + key.substring(1));
            Function function = defineFunction(at, "bios_" + name);
            function.setComment("BIOS " + key.charAt(0) + "(" + key.substring(1) + "h) " + name);
            labelled++;
        }
        println("Labelled " + labelled + " BIOS call stubs");
    }
}
