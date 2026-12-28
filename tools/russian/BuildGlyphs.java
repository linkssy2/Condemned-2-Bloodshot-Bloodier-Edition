// Developer tool. Convert the ImGui Roboto Medium font to Scaleform DefineFont3 shapes
// with JPEXS FFDec 26.5.0. Players only need the data file.
import com.jpexs.decompiler.flash.SWFOutputStream;
import com.jpexs.decompiler.flash.types.shaperecords.SHAPERECORD;
import java.awt.Font;
import java.awt.font.FontRenderContext;
import java.io.ByteArrayOutputStream;
import java.io.DataOutputStream;
import java.nio.file.Files;
import java.nio.file.Path;

class BuildGlyphs {
    public static void main(String[] args) throws Exception {
        // DefineFont3 stores 20 units per em subdivision. FFDec uses integer multiples of 1024.
        var font = Font.createFont(Font.TRUETYPE_FONT, Path.of(args[0]).toFile()).deriveFont(20480f);
        var frc = new FontRenderContext(null, true, true);
        String letters = "ЁАБВГДЕЖЗИЙКЛМНОПРСТУФХЦЧШЩЪЫЬЭЮЯабвгдежзийклмнопрстуфхцчшщъыьэюяё№";
        try (var out = new DataOutputStream(Files.newOutputStream(Path.of(args[1])))) {
            for (char c : letters.toCharArray()) {
                if (!font.canDisplay(c)) throw new IllegalArgumentException("Missing glyph " + c);
                var shape = SHAPERECORD.fontCharacterToSHAPE(font, font.getSize2D(), c);
                var data = new ByteArrayOutputStream();
                try (var swf = new SWFOutputStream(data, 8, "UTF-8")) {
                    swf.writeSHAPE(shape, 1);
                }
                int advance = Math.round(font.createGlyphVector(frc, new char[]{c}).getGlyphMetrics(0).getAdvance());
                if (data.size() < 10 || data.size() > 4096 || advance <= 0 || advance > 32767)
                    throw new IllegalStateException("Invalid glyph " + c);
                out.writeChar(c);
                out.writeShort(advance);
                out.writeShort(data.size());
                data.writeTo(out);
            }
        }
    }
}
