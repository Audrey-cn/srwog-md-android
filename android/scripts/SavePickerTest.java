package dev.wie.ps4recomp;

import java.nio.charset.StandardCharsets;

/** Compile with SavePicker.java, HudPlateDrawable.java and the Android SDK jar. */
public final class SavePickerTest {
    private static byte[] utf8(String value) { return value.getBytes(StandardCharsets.UTF_8); }

    public static void main(String[] args) {
        byte[][] data = {
            {1, 0}, null, null, null,
            utf8("5"), utf8("關卡 01"), utf8("●路線\n●資金\n●回合\n●SR\n●難易度"),
            utf8("9"), utf8("關卡 02"), utf8(""),
            utf8("9"), utf8("關卡 03"), utf8(""),
        };
        SavePicker.Slot[] slots = SavePicker.sorted(data);
        if (!slots[0].fresh || slots[1].index != 2 || slots[2].index != 3 || slots[3].index != 1)
            throw new AssertionError("New row, time order or original index lost");
        if (!slots[3].title.equals("關卡 01") || !slots[3].details.equals("路線     資金     回合     SR"))
            throw new AssertionError("Metadata");
        if (SavePicker.sorted(new byte[][]{{2, 0}}).length != 0) throw new AssertionError("Empty load");
    }
}
