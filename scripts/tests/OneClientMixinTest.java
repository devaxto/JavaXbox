package banditvault.oneclient.mixin;

import java.util.HashMap;
import java.util.zip.ZipFile;
import org.objectweb.asm.ClassReader;
import org.objectweb.asm.tree.ClassNode;
import org.objectweb.asm.tree.MethodInsnNode;
import org.objectweb.asm.tree.MethodNode;

public class OneClientMixinTest extends SoundSourcesMixin {
    private static MethodNode method(ZipFile jar, String name, String signature) throws Exception {
        ClassNode node = new ClassNode();
        try (var stream = jar.getInputStream(jar.getEntry("net/minecraft/unmapped/" + name + ".class"))) {
            new ClassReader(stream).accept(node, ClassReader.SKIP_DEBUG);
        }
        return node.methods.stream().filter(m -> (m.name + m.desc).equals(signature))
                .findFirst().orElseThrow(() -> new AssertionError(name + " missing " + signature));
    }

    public static void main(String[] args) throws Exception {
        try (var jar = new ZipFile(args[0])) {
            method(jar, "C_95462098", "m_93956703(IIF)V");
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
