import java.nio.file.Path;
import java.util.zip.ZipFile;

import net.fabricmc.loader.impl.launch.MappingConfiguration;
import net.fabricmc.loader.impl.lib.tinyremapper.NonClassCopyMode;
import net.fabricmc.loader.impl.lib.tinyremapper.OutputConsumerPath;
import net.fabricmc.loader.impl.lib.tinyremapper.TinyRemapper;
import net.fabricmc.loader.impl.lib.tinyremapper.TinyUtils;
import net.fabricmc.loader.impl.util.log.LogCategory;
import net.fabricmc.loader.impl.util.log.TinyRemapperLoggerAdapter;

public class RemapFabricClient {
    public static void main(String[] args) throws Exception {
        Path client = Path.of(args[0]);
        Path remapped = Path.of(args[1]);
        String classPrefix = args[2];
        var mappings = new MappingConfiguration().getMappings();
        if (!"official".equals(mappings.getSrcNamespace()) || mappings.getClasses().isEmpty()) {
            throw new IllegalStateException("Official-to-intermediary mappings were not loaded");
        }

        TinyRemapper remapper = TinyRemapper.newRemapper(new TinyRemapperLoggerAdapter(LogCategory.GAME_REMAP))
                .withMappings(TinyUtils.createMappingProvider(mappings, "official", "intermediary"))
                .rebuildSourceFilenames(true)
                .build();
        try (var output = new OutputConsumerPath.Builder(remapped).assumeArchive(true).build()) {
            output.addNonClassFiles(client, NonClassCopyMode.FIX_META_INF, remapper);
            var input = remapper.createInputTag();
            remapper.readInputsAsync(input, client);
            remapper.apply(output, input);
        } finally {
            remapper.finish();
        }

        try (var jar = new ZipFile(remapped.toFile())) {
            long mappedClasses = jar.stream()
                    .filter(entry -> entry.getName().startsWith(classPrefix))
                    .filter(entry -> entry.getName().endsWith(".class"))
                    .count();
            if (mappedClasses == 0) {
                throw new IllegalStateException("No intermediary classes found under " + classPrefix);
            }
            System.out.println("Fabric client remapped (" + mappedClasses + " intermediary classes)");
        }
    }
}
