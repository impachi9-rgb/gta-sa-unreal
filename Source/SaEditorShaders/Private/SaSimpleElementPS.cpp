#include "SaSimpleElementPS.h"

#include "Modules/ModuleManager.h"
#include "RenderResource.h"
#include "ShaderParameterUtils.h"

// Engine/Private/SimpleElementShaders.cpp (UE 5.8), FSimpleElementPS's constructor and
// SetParameters(BatchedParameters, TextureValue), unchanged.
FSaSimpleElementPS::FSaSimpleElementPS(const ShaderMetaType::CompiledShaderInitializerType& Initializer)
    : FGlobalShader(Initializer)
{
    InTexture.Bind(Initializer.ParameterMap, TEXT("InTexture"));
    InTextureSampler.Bind(Initializer.ParameterMap, TEXT("InTextureSampler"));
    TextureComponentReplicate.Bind(Initializer.ParameterMap, TEXT("TextureComponentReplicate"));
    TextureComponentReplicateAlpha.Bind(Initializer.ParameterMap, TEXT("TextureComponentReplicateAlpha"));
}

void FSaSimpleElementPS::SetParameters(FRHIBatchedShaderParameters& BatchedParameters, const FTexture* TextureValue)
{
    SetTextureParameter(BatchedParameters, InTexture, InTextureSampler, TextureValue);
    SetShaderValue(BatchedParameters, TextureComponentReplicate,
                   TextureValue->bGreyScaleFormat ? FLinearColor(1, 0, 0, 0) : FLinearColor(0, 0, 0, 0));
    SetShaderValue(BatchedParameters, TextureComponentReplicateAlpha,
                   TextureValue->bGreyScaleFormat ? FLinearColor(1, 0, 0, 0) : FLinearColor(0, 0, 0, 1));
}

IMPLEMENT_SHADER_TYPE(, FSaSimpleElementPS, TEXT("/Engine/Private/SimpleElementPixelShader.usf"), TEXT("Main"), SF_Pixel);

IMPLEMENT_MODULE(FDefaultModuleImpl, SaEditorShaders)
