# Steady reflections (`F4RHI_MIRROR_MOTION`)

An upscaler gathers detail over many frames and follows each pixel by its motion. The game gives the motion of the
surface. What a mirror shows moves differently: like a thing as far behind the mirror as the real one stands before it.
With the surface's motion, reflections smear when the camera moves.

On (default): the water pass and the reflection pass write the motion of what is mostly seen at each pixel (the mirror
picture, the surface with foam, or the bed), and the upscaler and frame generation get that (`MotionOf` in
`rt_reflect.hlsl`, `MirrorMotion` in `rt_water_game.inl`).

The water's rays also follow the frame's jitter now. Held still, they gave the upscaler the same ray a pixel for ever,
and it drew the blocks.

On a solid surface the mirror's motion is taken only where the mirror is more of the picture than the surface: its share is above 0.4 and above 1.5 x the
albedo's brightness. A bright floor with a pattern keeps the floor's motion.

Not used with Ray Reconstruction, which is told how far each reflection ray went instead.
