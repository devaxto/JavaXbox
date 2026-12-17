import java.nio.file.Files;
import java.nio.file.Path;
import java.util.HashSet;
import net.fabricmc.api.EnvType;
import net.fabricmc.loader.impl.launch.knot.Knot;

// Transform classes without initializing Minecraft, starting the game or opening a display.
public class OneClientRenderTest {
    public static void main(String[] args) throws Exception {
        String mode = args[0];
        if (mode.equals("HUD")) Files.writeString(Path.of("config", "bandit-render-mode"), mode);
        var loader = new Knot(EnvType.CLIENT).init(new String[]{});
        var pending = Path.of("config", "bandit-render-pending");
        boolean base = mode.equals("BASE");
        if (!System.getProperty("bandit.oneclient.renderActive", "BASE").equals(mode) || Files.exists(pending) == base)
            throw new AssertionError("Render plugin inactive");
        var handlers = new HashSet<String>();
        for (String id : new String[]{"82860087", "10350466", "03140863", "24410359", "29058632", "85740840", "24384787",
                "42232651", "93577926", "37925375", "71252617", "51094326", "16155876", "97866173",
                "94760802", "92437228", "93396801", "47540058", "30731159", "14917579"}) {
            var target = Class.forName("net.minecraft.unmapped.C_" + id, false, loader);
            for (var method : target.getDeclaredMethods()) handlers.add(method.getName());
        }
        for (String handler : new String[]{"banditBeginPart", "celeritas$beginIfNeeded", "argentum$reuseFrustum", "argentum$batchGradient",
                "polydium$mirroredViewport", "polydium$renderHologram"}) {
            if (handlers.stream().anyMatch(n -> n.contains(handler)) == base) throw new AssertionError(handler);
        }
        if (handlers.stream().anyMatch(n -> n.contains("banditHudFramebuffer")) != mode.equals("HUD")
                || handlers.stream().anyMatch(n -> n.contains("polydium$cacheHud")) != mode.equals("HUD"))
            throw new AssertionError("Wrong HUD framebuffer mode");
        if (!base) {
            Class.forName("org.polyfrost.polydium.client.GlStateMirror", true, loader);
            Class.forName("org.polyfrost.polydium.client.HudCache", false, loader);
            Class.forName("dev.rdh.argentum.impl.render.gui.hud.GradientBatch", false, loader);
            Class.forName("banditvault.oneclient.ModelBatch", true, loader);
            checkFrustum(loader);
        }
        // Simulate interruption in HUD mode. Next process must select Base without any render hooks.
        if (mode.equals("DIRECT")) Files.delete(pending);
        System.out.println("OneClient render transformations passed " + mode);
    }

    private static void checkFrustum(ClassLoader loader) throws Exception {
        var type = Class.forName("net.minecraft.unmapped.C_26019040", false, loader);
        var frustum = type.getConstructor().newInstance();
        var planes = (float[][]) type.getField("f_03140324").get(frustum);
        var check = type.getMethod("m_72199101", double.class, double.class, double.class,
                double.class, double.class, double.class);
        var random = new java.util.Random(189);
        for (int n = 0; n < 10000; n++) {
            double x = random.nextDouble(-5, 5), y = random.nextDouble(-5, 5), z = random.nextDouble(-5, 5);
            double dx = random.nextDouble(5), dy = random.nextDouble(5), dz = random.nextDouble(5);
            boolean visible = true;
            for (float[] p : planes) {
                for (int i = 0; i < 4; i++) p[i] = random.nextInt(9) - 4;
                boolean inside = false;
                for (int corner = 0; corner < 8; corner++) {
                    double a = (corner & 1) == 0 ? x : x + dx;
                    double b = (corner & 2) == 0 ? y : y + dy;
                    double c = (corner & 4) == 0 ? z : z + dz;
                    inside |= p[0] * a + p[1] * b + p[2] * c + p[3] > 0;
                }
                visible &= inside;
            }
            if ((boolean) check.invoke(frustum, x, y, z, x + dx, y + dy, z + dz) != visible)
                throw new AssertionError("Frustum mismatch " + n);
        }
    }
}
