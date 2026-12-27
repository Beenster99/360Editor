# The one renderer: preview uses it now, export will use it later, so they always match.
qt_add_library(e360_render STATIC PictureTextures.h PictureTextures.cpp Glimpse.h Glimpse.cpp JoinPass.h JoinPass.cpp Shadow.h Shadow.cpp ShadowPass.h ShadowPass.cpp LensJoin.h LensJoin.cpp LookTexture.h LookTexture.cpp Blend.h Effects.h EffectPass.h EffectPass.cpp CleanPass.h CleanPass.cpp InBetween.h BetweenPass.h BetweenPass.cpp Layer.h LayerPainter.h LayerPainter.cpp Overlay.h OverlayPainter.h OverlayPainter.cpp SphereWindow.h SphereWindow.cpp SphereView.h SphereView.cpp ViewUniforms.h ViewUniforms.cpp)
target_include_directories(e360_render PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/..")
target_link_libraries(e360_render PUBLIC e360_media e360_look Qt6::Quick PRIVATE Qt6::GuiPrivate)
set_target_properties(e360_render PROPERTIES AUTOMOC ON)
qt_add_shaders(e360_render "e360_shaders" PREFIX "/e360" BASE shaders
  GLSL "330,300es" HLSL 50 MSL 12
  FILES shaders/view.vert shaders/view.frag shaders/blur.frag shaders/effects.frag shaders/clean_find.frag shaders/clean_add.frag shaders/clean_smooth.frag shaders/between.frag shaders/overlay.vert shaders/overlay.frag)
