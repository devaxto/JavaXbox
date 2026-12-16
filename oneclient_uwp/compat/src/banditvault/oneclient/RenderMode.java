package banditvault.oneclient;

import java.io.IOException;
import java.nio.file.Files;
import java.nio.file.Path;

enum RenderMode {
    DIRECT("Direct"), HUD("HUD"), BASE("Base"), ORIGINAL("Original"), PACK("Pack");

    final String label;
    RenderMode(String label) { this.label = label; }

    static RenderMode begin(Path config) throws IOException {
        Files.createDirectories(config);
        Path pending = config.resolve("bandit-render-pending");
        if (Files.exists(pending)) {
            BASE.save(config);
            Files.delete(pending);
            System.err.println("[Bandit] Previous render startup interrupted. Restoring base renderer.");
            return BASE;
        }
        Path file = config.resolve("bandit-render-mode");
        RenderMode mode = Files.exists(file) ? valueOf(Files.readString(file).trim()) : DIRECT;
        if (mode != BASE) Files.createFile(pending);
        return mode;
    }

    void save(Path config) throws IOException {
        Files.createDirectories(config);
        Files.writeString(config.resolve("bandit-render-mode"), this == ORIGINAL || this == PACK ? "BASE" : name());
        Files.writeString(config.resolve("bandit-original-mode"), this == ORIGINAL ? "ORIGINAL_V3" : this == PACK ? "PACK" : "BASE");
    }
}
