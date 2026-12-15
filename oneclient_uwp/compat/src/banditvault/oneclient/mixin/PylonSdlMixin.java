package banditvault.oneclient.mixin;

import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.Pseudo;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Coerce;
import org.spongepowered.asm.mixin.injection.Redirect;

@Pseudo
@Mixin(targets = "pl.tomgirl.pylon.window.DisplaySdl", remap = false)
abstract class PylonSdlMixin {
    // Bandit sets SDL hints before starting Java. Replacing the allocator now
    // would free pre-existing SDL allocations through Java callbacks.
    @Redirect(method = "initSdlVideo()V", at = @At(value = "INVOKE",
            target = "Lorg/lwjgl/sdl/SDLStdinc;SDL_SetMemoryFunctions(Lorg/lwjgl/sdl/SDL_malloc_funcI;Lorg/lwjgl/sdl/SDL_calloc_funcI;Lorg/lwjgl/sdl/SDL_realloc_funcI;Lorg/lwjgl/sdl/SDL_free_funcI;)Z"))
    private boolean banditKeepNativeAllocator(@Coerce Object malloc, @Coerce Object calloc,
            @Coerce Object realloc, @Coerce Object free) {
        System.out.println("[Bandit] Pylon initializing SDL video with the existing UWP allocator");
        return false;
    }
}
