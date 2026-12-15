package banditvault.oneclient;

import java.awt.image.BufferedImage;
import java.awt.image.DataBufferInt;

/** Convert 1.8.9 skins without constructing an AWT graphics device on Xbox. */
public final class SkinPixels {
    private static final int SIZE = 64;

    private SkinPixels() {}

    public static BufferedImage convert(BufferedImage input) {
        if (input == null) return null;
        BufferedImage result = new BufferedImage(SIZE, SIZE, BufferedImage.TYPE_INT_ARGB);
        int[] pixels = ((DataBufferInt) result.getRaster().getDataBuffer()).getData();
        int width = Math.min(input.getWidth(), SIZE);
        int height = Math.min(input.getHeight(), SIZE);
        input.getRGB(0, 0, width, height, pixels, 0, SIZE);
        // A transparent source drawn on an empty canvas contributes no RGB.
        for (int i = 0; i < pixels.length; i++) {
            if ((pixels[i] >>> 24) == 0) pixels[i] = 0;
        }
        if (input.getHeight() == 32) {
            mirrorLimb(pixels, 0, 16);
            mirrorLimb(pixels, 40, 32);
        }

        // Preserve the vanilla order: the head overlay test overlaps the torso.
        opaque(pixels, 0, 0, 32, 16);
        clearSolidOverlay(pixels, 32, 0, 64, 32);
        opaque(pixels, 0, 16, 64, 32);
        clearSolidOverlay(pixels, 0, 32, 16, 48);
        clearSolidOverlay(pixels, 16, 32, 40, 48);
        clearSolidOverlay(pixels, 40, 32, 56, 48);
        clearSolidOverlay(pixels, 0, 48, 16, 64);
        opaque(pixels, 16, 48, 48, 64);
        clearSolidOverlay(pixels, 48, 48, 64, 64);
        return result;
    }

    private static void mirrorLimb(int[] pixels, int src, int dst) {
        // Top and bottom retain their positions. Swap the two side faces.
        for (int y = 0; y < 16; y++) {
            for (int x = y < 4 ? 4 : 0; x < (y < 4 ? 12 : 16); x++) {
                int face = x / 4;
                int sourceFace = (y >= 4 && (face == 0 || face == 2)) ? 2 - face : face;
                int sourceX = src + sourceFace * 4 + 3 - x % 4;
                pixels[(48 + y) * SIZE + dst + x] = pixels[(16 + y) * SIZE + sourceX];
            }
        }
    }

    private static void opaque(int[] pixels, int x0, int y0, int x1, int y1) {
        for (int y = y0; y < y1; y++) {
            for (int x = x0; x < x1; x++) pixels[y * SIZE + x] |= 0xff000000;
        }
    }

    private static void clearSolidOverlay(int[] pixels, int x0, int y0, int x1, int y1) {
        for (int y = y0; y < y1; y++) {
            for (int x = x0; x < x1; x++) {
                if ((pixels[y * SIZE + x] >>> 24) < 128) return;
            }
        }
        for (int y = y0; y < y1; y++) {
            for (int x = x0; x < x1; x++) pixels[y * SIZE + x] &= 0x00ffffff;
        }
    }
}
