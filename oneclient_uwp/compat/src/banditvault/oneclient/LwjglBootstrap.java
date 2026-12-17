package banditvault.oneclient;

import java.nio.file.Files;
import java.nio.file.Path;
import java.util.function.Consumer;
import net.fabricmc.loader.api.entrypoint.PreLaunchEntrypoint;
import net.fabricmc.loader.impl.launch.FabricLauncherBase;

public final class LwjglBootstrap implements PreLaunchEntrypoint {
    @Override
    public void onPreLaunch() {
        if (Boolean.getBoolean("bandit.oneclient.original")) {
            OneClientUwp.watchStartup();
            return;
        }
        var launcher = FabricLauncherBase.getLauncher();
        register(Path.of(System.getProperty("bandit.oneclient.lwjglDir")),
                launcher::addToClassPath, launcher.getTargetClassLoader());
    }

    public static void register(Path dir, Consumer<Path> addJar, ClassLoader target) {
        for (String file : new String[] {"lwjgl.jar", "lwjgl_util.jar"}) {
            Path jar = dir.resolve(file);
            if (!Files.isRegularFile(jar)) {
                throw new IllegalStateException("Missing OneClient library " + jar);
            }
            addJar.accept(jar);
        }

        // Resolve through Knot before Minecraft starts, without initializing the native display.
        for (String name : new String[] {"org.lwjgl.LWJGLException", "org.lwjgl.opengl.OpenGLException",
                "org.lwjgl.opengl.Display", "org.lwjgl.opengl.GL11", "org.lwjgl.input.Keyboard",
                "org.lwjgl.input.Mouse", "org.lwjgl.util.glu.GLU"}) {
            try {
                Class.forName(name, false, target);
            } catch (ClassNotFoundException e) {
                throw new IllegalStateException("Knot cannot load " + name + " from " + dir, e);
            }
        }
        System.out.println("[Bandit OneClient] LWJGL2 classes ready in Knot");
    }
}
