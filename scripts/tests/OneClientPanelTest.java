package banditvault.oneclient;

import java.nio.file.Files;
import java.util.ArrayList;

public class OneClientPanelTest implements ModPanel.Painter {
    private final ArrayList<String> labels = new ArrayList<>();
    public void box(int top, int bottom, int color) {}
    public void text(String label, int x, int y, int color) { labels.add(label); }

    private void check(ModPanel panel, String... states) throws Throwable {
        labels.clear();
        panel.draw(this, 0, 0);
        for (String state : states) {
            if (!labels.contains(state)) throw new AssertionError(state + " missing from " + labels);
        }
    }

    public static void main(String[] args) throws Throwable {
        System.setProperty("bandit.oneclient.cpu", "  Test    CPU  ");
        if (!HardwareInfo.CPU.startsWith("Test CPU / ")
                || !HardwareInfo.rendererLabel("llvmpipe (LLVM)").startsWith("Software:")
                || !HardwareInfo.rendererLabel("D3D12 (Microsoft Basic Render Driver)").startsWith("Software:")
                || !HardwareInfo.rendererLabel("D3D12 (AMD)").equals("GL: D3D12 (AMD)")
                || !HardwareInfo.rendererLabel(null).equals("GL: unavailable")) throw new AssertionError();
        for (long i = 0; i <= 40; i++) {
            long start = i * 50_000_000L;
            HardwareInfo.record(start, start + 8_000_000L);
        }
        if (!HardwareInfo.timings.equals("Frame 50 ms / Display 8 ms")) throw new AssertionError(HardwareInfo.timings);
        var config = Files.createTempDirectory("bandit-mod-panel");
        var marker = config.resolve("bandit-off-legacy-skin-layers");
        var test = new OneClientPanelTest();
        try {
            Files.writeString(config.resolve("bandit-original-stage"), "GL window");
            var panel = new ModPanel(config, id -> !id.equals("tooltipscroll"));
            test.check(panel, "Last step: GL window");
            if (panel.click(10, 110, 0) || !panel.click(10, 10, 0)) throw new AssertionError();
            test.check(panel, "OneClient   10/11", "Missing", "ON");
            panel.click(10, 202, 0);
            if (panel.hardware || new ModPanel(config, id -> true).hardware) throw new AssertionError();
            panel.click(10, 202, 0);
            if (!panel.hardware) throw new AssertionError();
            panel.click(10, 220, 0);
            test.check(panel, "Original*");
            if (!Files.readString(config.resolve("bandit-original-mode")).equals("ORIGINAL_V3")) throw new AssertionError();
            panel.click(10, 220, 0);
            test.check(panel, "Pack*");
            if (!Files.readString(config.resolve("bandit-original-mode")).equals("PACK")) throw new AssertionError();
            panel.click(10, 220, 0);
            test.check(panel, "Direct*");
            if (RenderMode.begin(config) != RenderMode.DIRECT) throw new AssertionError();
            new ModPanel(config, id -> true);
            if (Files.exists(config.resolve("bandit-render-pending"))) throw new AssertionError();
            panel.click(10, 220, 0);
            test.check(panel, "HUD*");
            panel.click(10, 220, 0);
            test.check(panel, "Base");
            panel.click(10, 28, 0);
            if (Files.exists(config.resolve("bandit-off-sarcio"))) throw new AssertionError();
            panel.click(10, 110, 0);
            if (!Files.exists(marker)) throw new AssertionError();
            test.check(panel, "OFF*");
            var restart = new ModPanel(config, id -> !id.equals("legacy-skin-layers"));
            restart.click(10, 10, 0);
            test.check(restart, "OFF");
            restart.click(10, 110, 0);
            test.check(restart, "ON*");
            if (Files.exists(marker)) throw new AssertionError();
        } finally {
            Files.deleteIfExists(config.resolve("bandit-hide-hardware"));
            Files.deleteIfExists(config.resolve("bandit-render-mode"));
            Files.deleteIfExists(config.resolve("bandit-render-pending"));
            Files.deleteIfExists(config.resolve("bandit-original-mode"));
            Files.deleteIfExists(config.resolve("bandit-original-stage"));
            Files.deleteIfExists(marker);
            Files.deleteIfExists(config);
        }
        System.out.println("OneClient panel tests passed.");
    }
}
