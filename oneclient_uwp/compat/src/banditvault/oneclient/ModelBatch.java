package banditvault.oneclient;

import java.lang.invoke.MethodHandle;
import java.lang.invoke.MethodHandles;

/** Resolved once on the render thread, without a compile-time dependency on the game JAR. */
public final class ModelBatch {
    private static final MethodHandle BEGIN, END;
    static {
        try {
            var lookup = MethodHandles.publicLookup();
            var tessellator = Class.forName("net.minecraft.unmapped.C_96603444");
            var instance = tessellator.getMethod("m_23865043").invoke(null);
            var buffer = tessellator.getMethod("m_74061400").invoke(instance);
            var format = Class.forName("net.minecraft.unmapped.C_90362304").getField("f_56603916");
            var begin = buffer.getClass().getMethod("m_90389466", int.class, format.getType());
            BEGIN = MethodHandles.insertArguments(lookup.unreflect(begin).bindTo(buffer), 0,
                    7 /* GL_QUADS */, format.get(null));
            END = lookup.unreflect(tessellator.getMethod("m_70070273")).bindTo(instance);
        } catch (ReflectiveOperationException e) {
            throw new ExceptionInInitializerError(e);
        }
    }

    public static void begin() throws Throwable { BEGIN.invokeExact(); }
    public static void end() throws Throwable { END.invokeExact(); }
}
