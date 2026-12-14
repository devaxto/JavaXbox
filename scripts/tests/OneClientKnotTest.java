package net.fabricmc.loader.impl.launch.knot;

import banditvault.oneclient.LwjglBootstrap;
import java.nio.file.Path;
import net.fabricmc.api.EnvType;

public final class OneClientKnotTest {
    public static void main(String[] args) throws Exception {
        var knot = KnotClassLoaderInterface.create(false, false, EnvType.CLIENT, null);
        ClassLoader target = knot.getClassLoader();
        LwjglBootstrap.register(Path.of(args[0]), knot::addCodeSource, target);
        for (String name : new String[] {"org.lwjgl.opengl.OpenGLException", "org.lwjgl.util.glu.GLU"}) {
            if (Class.forName(name, false, target).getClassLoader() != target) {
                throw new AssertionError("Unexpected parent loader for " + name);
            }
        }
    }
}
