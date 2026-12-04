package com.termux.waycomp.extrakeys;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertNotNull;
import static org.junit.Assert.assertNull;
import static org.junit.Assert.assertTrue;

import org.junit.Test;

public final class ExtraKeySpecTest {

    @Test
    public void defaultConfigParsesWithoutUnknownNames() {
        ExtraKeySpec.ParseResult r = ExtraKeySpec.parse(ExtraKeySpec.DEFAULT_CONFIG);
        assertTrue("unknown: " + r.unknownNames, r.unknownNames.isEmpty());
        assertEquals(15, r.keys.size());
    }

    @Test
    public void evdevCodesMatchLinuxInputEventCodes() {
        assertEquals(1, ExtraKeySpec.lookup("ESC").evdev);
        assertEquals(15, ExtraKeySpec.lookup("TAB").evdev);
        assertEquals(29, ExtraKeySpec.lookup("CTRL").evdev);
        assertEquals(56, ExtraKeySpec.lookup("ALT").evdev);
        assertEquals(42, ExtraKeySpec.lookup("SHIFT").evdev);
        assertEquals(102, ExtraKeySpec.lookup("HOME").evdev);
        assertEquals(107, ExtraKeySpec.lookup("END").evdev);
        assertEquals(110, ExtraKeySpec.lookup("INS").evdev);
        assertEquals(111, ExtraKeySpec.lookup("DEL").evdev);
        assertEquals(104, ExtraKeySpec.lookup("PGUP").evdev);
        assertEquals(109, ExtraKeySpec.lookup("PGDN").evdev);
        assertEquals(103, ExtraKeySpec.lookup("UP").evdev);
        assertEquals(108, ExtraKeySpec.lookup("DOWN").evdev);
        assertEquals(105, ExtraKeySpec.lookup("LEFT").evdev);
        assertEquals(106, ExtraKeySpec.lookup("RIGHT").evdev);
        assertEquals(59, ExtraKeySpec.lookup("F1").evdev);
        assertEquals(68, ExtraKeySpec.lookup("F10").evdev);
        assertEquals(87, ExtraKeySpec.lookup("F11").evdev);
        assertEquals(88, ExtraKeySpec.lookup("F12").evdev);
    }

    @Test
    public void onlyCtrlAltShiftAreModifiers() {
        assertTrue(ExtraKeySpec.lookup("CTRL").modifier);
        assertTrue(ExtraKeySpec.lookup("ALT").modifier);
        assertTrue(ExtraKeySpec.lookup("SHIFT").modifier);
        assertFalse(ExtraKeySpec.lookup("ESC").modifier);
        assertFalse(ExtraKeySpec.lookup("TAB").modifier);
    }

    @Test
    public void lookupIsCaseInsensitiveAndTrimmed() {
        assertNotNull(ExtraKeySpec.lookup("  ctrl "));
        assertEquals("PGUP", ExtraKeySpec.lookup("pgUp").label);
    }

    @Test
    public void unknownNamesAreReportedButDoNotDropValidKeys() {
        ExtraKeySpec.ParseResult r = ExtraKeySpec.parse("ESC,BOGUS,TAB");
        assertEquals(2, r.keys.size());
        assertEquals("ESC", r.keys.get(0).label);
        assertEquals("TAB", r.keys.get(1).label);
        assertEquals(1, r.unknownNames.size());
        assertEquals("BOGUS", r.unknownNames.get(0));
    }

    @Test
    public void blankEntriesAndWhitespaceAreSkipped() {
        ExtraKeySpec.ParseResult r = ExtraKeySpec.parse(" ESC , , TAB,,");
        assertEquals(2, r.keys.size());
        assertTrue(r.unknownNames.isEmpty());
    }

    @Test
    public void nullAndEmptyConfigGiveNoKeys() {
        assertEquals(0, ExtraKeySpec.parse(null).keys.size());
        assertEquals(0, ExtraKeySpec.parse("").keys.size());
    }

    @Test
    public void lookupOfUnknownNameIsNull() {
        assertNull(ExtraKeySpec.lookup("NOPE"));
        assertNull(ExtraKeySpec.lookup(null));
    }

    @Test
    public void supportedNamesAreSortedAndComplete() {
        java.util.List<String> names = ExtraKeySpec.supportedNames();
        assertEquals(names.size(), new java.util.HashSet<>(names).size());
        for (int i = 1; i < names.size(); i++) {
            assertTrue(names.get(i - 1).compareTo(names.get(i)) < 0);
        }
        assertTrue(names.contains("F12"));
    }
}
