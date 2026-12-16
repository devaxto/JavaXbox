package banditvault.oneclient;

import java.io.IOException;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.function.Predicate;

final class ModPanel {
    private static final String[] IDS = {"sarcio", "starlight", "asynclogger", "exploint", "osl",
            "fabric-language-kotlin", "legacy-skin-layers", "legacy-waveycapes", "itemphysiclite",
            "tooltipscroll", "keyyyyyyyy"};
    private static final String[] NAMES = {"Sarcio", "Starlight", "Async Logger", "Exploint", "OSL",
            "Fabric Kotlin", "3D Skin Layers", "Wavey Capes", "ItemPhysic Lite", "Tooltip Scroll", "Key Repeat"};
    private static final int OPTIONAL = 6;
    private static final int TOP = 25, ROW = 14;
    private static final int HARDWARE_ROW = TOP + ROW * IDS.length + 17;
    private static final int RENDER_ROW = HARDWARE_ROW + 18;
    private final RenderMode active = RenderMode.valueOf(System.getProperty("bandit.oneclient.renderActive", "BASE"));
    private RenderMode selected = active;
    private final Path config;
    boolean hardware;
    private final boolean[] loaded = new boolean[IDS.length];
    private final boolean[] off = new boolean[IDS.length];
    private final boolean[] initiallyOff = new boolean[IDS.length];
    private final String title;
    private String previousStage;
    private boolean open, failed;

    ModPanel(Path config, Predicate<String> isLoaded) {
        this.config = config;
        try {
            Files.deleteIfExists(config.resolve("bandit-render-pending"));
            Path stage = config.resolve("bandit-original-stage");
            if (Files.isRegularFile(stage) && Files.size(stage) <= 24) {
                String value = Files.readString(stage).trim();
                if (value.matches("[A-Za-z0-9 ]{1,20}")) previousStage = value;
            }
        } catch (IOException e) {
            System.err.println("[Bandit] Could not confirm render startup: " + e);
        }
        hardware = !Files.exists(config.resolve("bandit-hide-hardware"));
        int count = 0;
        for (int i = 0; i < IDS.length; i++) {
            loaded[i] = isLoaded.test(IDS[i]);
            if (loaded[i]) count++;
            if (i >= OPTIONAL) initiallyOff[i] = off[i] = Files.exists(marker(i));
            System.out.println("[Bandit OneClient] " + IDS[i] + " loaded=" + loaded[i]);
        }
        title = "OneClient   " + count + "/" + IDS.length;
    }

    private Path marker(int index) {
        return config.resolve("bandit-off-" + IDS[index]);
    }

    boolean click(int x, int y, int button) {
        if (button != 0) return false;
        if (x >= 4 && x < 166 && y >= 4 && y < 22) {
            open = !open;
            return true;
        }
        if (!open) return false;
        if (x >= 4 && x < 166 && y >= RENDER_ROW && y < RENDER_ROW + 18) {
            RenderMode next = switch (selected) {
                case BASE -> RenderMode.ORIGINAL;
                case ORIGINAL -> RenderMode.PACK;
                case PACK -> RenderMode.DIRECT;
                case DIRECT -> RenderMode.HUD;
                case HUD -> RenderMode.BASE;
            };
            try {
                next.save(config);
                selected = next;
                failed = false;
            } catch (IOException e) {
                failed = true;
                System.err.println("[Bandit] Cannot save render mode: " + e);
            }
            return true;
        }
        if (x >= 4 && x < 166 && y >= HARDWARE_ROW && y < HARDWARE_ROW + 18) {
            try {
                Files.createDirectories(config);
                Path hidden = config.resolve("bandit-hide-hardware");
                if (hardware) Files.createFile(hidden);
                else Files.deleteIfExists(hidden);
                hardware = !hardware;
                failed = false;
            } catch (IOException e) {
                failed = true;
                System.err.println("[Bandit OneClient] Cannot save HUD settings: " + e);
            }
            return true;
        }
        if (x < 4 || x >= 166 || y < TOP || y >= TOP + ROW * IDS.length) {
            open = false;
            return true;
        }
        int i = (y - TOP) / ROW;
        if (i >= OPTIONAL) {
            try {
                Files.createDirectories(config);
                if (off[i]) Files.deleteIfExists(marker(i));
                else Files.createFile(marker(i));
                off[i] = !off[i];
                failed = false;
            } catch (IOException e) {
                failed = true;
                System.err.println("[Bandit OneClient] Cannot save " + IDS[i] + ": " + e);
            }
        }
        return true;
    }

    interface Painter {
        void box(int top, int bottom, int color) throws Throwable;
        void text(String label, int x, int y, int color) throws Throwable;
    }

    void draw(Painter painter, int x, int y) throws Throwable {
        boolean inside = x >= 4 && x < 166;
        painter.box(4, 22, inside && y >= 4 && y < 22 ? 0xff225641 : 0xee101c1a);
        painter.text(title, 10, 9, 0x75F0AB);
        painter.text(open ? "[-]" : "[+]", 141, 9, 0xffffff);
        if (!open) {
            if (previousStage != null) {
                painter.box(22, 38, 0xee101c1a);
                painter.text("Last step: " + previousStage, 10, 26, 0xffcf73);
            }
            return;
        }
        int end = TOP + ROW * IDS.length;
        painter.box(22, end + 17, 0xf5101719);
        for (int i = 0; i < IDS.length; i++) {
            int top = TOP + ROW * i;
            if (i >= OPTIONAL && inside && y >= top && y < top + ROW)
                painter.box(top, top + ROW, 0xff225641);
            painter.text(NAMES[i], 10, top + 3, i >= OPTIONAL ? 0xffffff : 0xabbccc);
            boolean pending = off[i] != initiallyOff[i];
            String state = pending ? (off[i] ? "OFF*" : "ON*") : loaded[i] ? "ON" : off[i] ? "OFF" : "Missing";
            painter.text(state, 119, top + 3, pending ? 0xffcf73 : loaded[i] ? 0x75f0ab : 0xff9999);
        }
        painter.box(HARDWARE_ROW, HARDWARE_ROW + 18, inside && y >= HARDWARE_ROW && y < HARDWARE_ROW + 18
                ? 0xff225641 : 0xff142e28);
        painter.text("Hardware HUD", 10, HARDWARE_ROW + 5, 0xffffff);
        painter.text(hardware ? "ON" : "OFF", 119, HARDWARE_ROW + 5, 0x75f0ab);
        painter.box(RENDER_ROW, RENDER_ROW + 18, inside && y >= RENDER_ROW && y < RENDER_ROW + 18
                ? 0xff225641 : 0xff101c1a);
        painter.text("Client / Render", 10, RENDER_ROW + 5, 0xffffff);
        painter.text(selected.label + (selected != active ? "*" : ""), 106, RENDER_ROW + 5, 0x75f0ab);
        painter.text(failed ? "Save failed" : "* Restart for changes", 10, end + 4, 0xffcf73);
    }
}
