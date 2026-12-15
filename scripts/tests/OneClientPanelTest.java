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
        var config = Files.createTempDirectory("bandit-mod-panel");
        var marker = config.resolve("bandit-off-legacy-skin-layers");
        var test = new OneClientPanelTest();
        try {
            var panel = new ModPanel(config, id -> !id.equals("tooltipscroll"));
            if (panel.click(10, 110, 0) || !panel.click(10, 10, 0)) throw new AssertionError();
            test.check(panel, "OneClient   10/11", "Missing", "ON");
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
            Files.deleteIfExists(marker);
            Files.deleteIfExists(config);
        }
        System.out.println("OneClient panel tests passed.");
    }
}
