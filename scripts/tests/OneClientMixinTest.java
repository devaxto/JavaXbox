package banditvault.oneclient.mixin;

import java.awt.Graphics;
import java.awt.Image;
import java.awt.image.BufferedImage;
import java.awt.image.ImageObserver;
import java.util.HashMap;
import java.util.zip.ZipFile;
import org.objectweb.asm.ClassReader;
import org.objectweb.asm.tree.ClassNode;
import org.objectweb.asm.tree.MethodInsnNode;
import org.objectweb.asm.tree.MethodNode;

public class OneClientMixinTest extends SoundSourcesMixin {
    private static MethodNode method(ZipFile jar, String name, String signature) throws Exception {
        ClassNode node = new ClassNode();
        try (var stream = jar.getInputStream(jar.getEntry("net/minecraft/" + (name.startsWith("client/") ? "" : "unmapped/") + name + ".class"))) {
            new ClassReader(stream).accept(node, ClassReader.SKIP_DEBUG);
        }
        return node.methods.stream().filter(m -> (m.name + m.desc).equals(signature))
                .findFirst().orElseThrow(() -> new AssertionError(name + " missing " + signature));
    }

    private static void verifyLayers(ZipFile jar, String name, int expected) throws Exception {
        var load = method(jar, name, "m_18285387(Lnet/minecraft/unmapped/C_52500310;)V");
        int pairs = 0;
        boolean pending = false;
        for (var instruction : load.instructions) {
            if (!(instruction instanceof MethodInsnNode call)) continue;
            String target = call.owner + "." + call.name + call.desc;
            if (pending) {
                if (!target.equals("java/awt/Graphics.drawImage(Ljava/awt/Image;IILjava/awt/image/ImageObserver;)Z"))
                    throw new AssertionError("Unexpected call after getGraphics: " + target);
                pairs++;
                pending = false;
            } else if (target.equals("java/awt/image/BufferedImage.getGraphics()Ljava/awt/Graphics;")) {
                pending = true;
            } else if (call.owner.equals("java/awt/Graphics")) {
                throw new AssertionError("Unpaired graphics call in " + name);
            }
        }
        if (pending || pairs != expected) throw new AssertionError("Unexpected graphics calls in " + name);
    }

    private static void testLayers(boolean reference) throws Exception {
        var begin = LayeredTextureMixin.class.getDeclaredMethod("banditBeginLayer", BufferedImage.class);
        var draw = LayeredTextureMixin.class.getDeclaredMethod("banditDrawLayer", Graphics.class,
                Image.class, int.class, int.class, ImageObserver.class);
        begin.setAccessible(true);
        draw.setAccessible(true);
        var target = new LayeredTextureMixin() {};
        var layer = new BufferedImage(5, 1, BufferedImage.TYPE_4BYTE_ABGR);
        layer.setRGB(1, 0, 0xff00ff00);
        layer.setRGB(2, 0, 0x80ff0000);
        layer.setRGB(3, 0, 0x80ff0000);
        for (int type : new int[]{BufferedImage.TYPE_INT_ARGB, BufferedImage.TYPE_4BYTE_ABGR}) {
            var dst = new BufferedImage(4, 1, type);
            for (int x = 0; x < 3; x++) dst.setRGB(x, 0, 0xff0000ff);
            int[] expected = {0xff0000ff, 0xff00ff00, 0xff80007f, 0x80ff0000};
            if (reference) {
                var desktop = new BufferedImage(4, 1, type);
                desktop.setData(dst.getRaster());
                var graphics = desktop.createGraphics();
                try { graphics.drawImage(layer, 0, 0, null); }
                finally { graphics.dispose(); }
                expected = desktop.getRGB(0, 0, 4, 1, null, 0, 4);
            }
            draw.invoke(target, begin.invoke(target, dst), layer, 0, 0, null);
            for (int x = 0; x < 4; x++) {
                if (dst.getRGB(x, 0) != expected[x]) throw new AssertionError("Layer mismatch at " + x);
            }
        }
        System.out.println("Layered texture tests passed.");
    }

    public static void main(String[] args) throws Exception {
        try (var jar = new ZipFile(args[0])) {
            method(jar, "C_16155876", "m_24812603()Ljava/lang/String;");
            var update = method(jar, "client/Minecraft", "m_66101954()V");
            int updates = 0;
            for (var instruction : update.instructions) {
                if (instruction instanceof MethodInsnNode call && call.owner.equals("org/lwjgl/opengl/Display")
                        && call.name.equals("update") && call.desc.equals("()V")) updates++;
            }
            if (updates != 1) throw new AssertionError("Unexpected Display.update count: " + updates);
            verifyLayers(jar, "C_75568734", 1);
            verifyLayers(jar, "C_80745364", 2);
            testLayers(args.length > 1);
            method(jar, "C_95462098", "m_93956703(IIF)V");
            method(jar, "C_95462098", "m_23755539(III)V");
            method(jar, "C_29058632", "m_57734177(IIIII)V");
            method(jar, "C_97866173", "m_94668477(F)V");
            var playing = method(jar, "C_03111506$C_56854011", "playing(Ljava/lang/String;)Z");
            int lookups = 0;
            for (var instruction : playing.instructions) {
                if (instruction instanceof MethodInsnNode call && call.owner.equals("java/util/HashMap")
                        && call.name.equals("get") && call.desc.equals("(Ljava/lang/Object;)Ljava/lang/Object;")) {
                    lookups++;
                }
            }
            if (lookups != 1) throw new AssertionError("Unexpected audio source lookup count: " + lookups);
        }
        var guard = SoundSourcesMixin.class.getDeclaredMethod("banditSource", HashMap.class, Object.class);
        guard.setAccessible(true);
        var target = new OneClientMixinTest();
        var sources = new HashMap<String, Object>();
        Object sound = new Object();
        sources.put("active", sound);
        if (guard.invoke(target, null, "active") != null || guard.invoke(target, sources, "missing") != null
                || guard.invoke(target, sources, "active") != sound) {
            throw new AssertionError("Incorrect sound lookup");
        }
        System.out.println("OneClient menu, HUD and audio targets verified. Sound lookup tests passed.");
    }
}
