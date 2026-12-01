#pragma once

#include "GlobalShader.h"
#include "ShaderParameters.h"

class FTexture;

// A copy of the engine's FSimpleElementPS (Engine/Public/SimpleElementShaders.h): the same source,
// entry point, compilation environment and parameters, so the same bytecode. FSimpleElementPS is
// not exported from Engine, so only the monolithic game links against it; the editor, which loads
// Engine as a DLL, draws with this type instead (SaElementPixelShader.h picks one).
class FSaSimpleElementPS : public FGlobalShader
{
    DECLARE_EXPORTED_SHADER_TYPE(FSaSimpleElementPS, Global, SAEDITORSHADERS_API);

public:
    SAEDITORSHADERS_API FSaSimpleElementPS(const ShaderMetaType::CompiledShaderInitializerType& Initializer);
    FSaSimpleElementPS() {}

    // FSimpleElementPS::SetParameters(BatchedParameters, TextureValue).
    SAEDITORSHADERS_API void SetParameters(FRHIBatchedShaderParameters& BatchedParameters, const FTexture* TextureValue);

private:
    LAYOUT_FIELD(FShaderResourceParameter, InTexture)
    LAYOUT_FIELD(FShaderResourceParameter, InTextureSampler)
    LAYOUT_FIELD(FShaderParameter, TextureComponentReplicate)
    LAYOUT_FIELD(FShaderParameter, TextureComponentReplicateAlpha)
};
