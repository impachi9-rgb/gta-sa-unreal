// The camera weapon's photograph (bug 263, docs/notes/photograph.ru.md): CWeapon::TakePhotograph's
// "camflash" FX, the frame CPostEffects::Render writes to the gallery one drawn frame later, and
// CSpecialFX::Render2DFXs' white flash with the clock stopped. The flags and their frames are the
// core's (Photograph.h); this file grabs the picture, writes the JPEG and draws the flash.
#include "SaBootstrapGameMode.h"
#include "SaBootstrapFx.h"
#include "SaUserFiles.h"

#include "Engine/Canvas.h"
#include "Engine/GameViewportClient.h"
#include "CanvasItem.h"
#include "HAL/FileManager.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "UnrealClient.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaPhoto, Log, All);

void ASaBootstrapGameMode::FirePedCamera(const sa::Vector3& Origin)
{
    // 0x6866F4: CWeapon::Fire(ped, &origin, nullptr, nullptr, nullptr, nullptr) of the camera.
    PhotoFireOrigin = Origin;
    FirePedWeapon(Origin, Origin);
}

bool ASaBootstrapGameMode::TakePedPhotograph()
{
    // CWeapon::TakePhotograph (0x73C1F0): the camflash system at the origin, played and killed,
    // whatever the camera mode.
    if (FSaFxHost* Fx = JetPackFxHost(); Fx && Fx->IsLoaded())
    {
        const sa::fx::Handle System = Fx->Create("camflash", PhotoFireOrigin, nullptr, false);
        if (System >= 0)
        {
            Fx->Manager().PlayAndKill(System, Fx->World());
        }
    }
    if (!TakePlayerPhotograph()) // MODE_CAMERA, CPickups::PictureTaken, the stat (SaBootstrapPickups.cpp)
    {
        return false;
    }
    sa::TakePhotographFlags(Photo);
    static bool bLogged = false;
    if (!bLogged)
    {
        bLogged = true;
        UE_LOG(LogSaPhoto, Display,
            TEXT("Photo: the peds' bHasBeenPhotographed and the objects' photographed flag of TakePhotograph "
                 "(0x73C2A0..0x73C5A0) and the camera speeds Render2DFXs zeroes are not ported."));
    }
    return true;
}

void ASaBootstrapGameMode::PhotoFrame(float DeltaSeconds)
{
    // CPostEffects::Render, once per drawn frame. The save-in-progress byte and the menu's
    // activate-next-frame byte have no counterpart here: both read false.
    sa::PhotoRenderInputs In;
    In.savePhotos = MenuSettings.savePhotos;
    const sa::PhotoRenderResult Result = sa::PhotoRender(Photo, In);
    if (Result.taken)
    {
        UE_LOG(LogSaPhoto, Display, TEXT("Photo: photograph taken%s."),
            Result.saveFrame ? TEXT(", saving to the gallery") : TEXT(" (store photos is off)"));
    }
    if (Result.saveFrame)
    {
        SavePhotoToGallery();
    }
    // CSpecialFX::Render2DFXs, on the executable's 30 frames a second.
    const int32 Ticks = sa::SnapShotTicks(PhotoSnapAccumulatorMs, DeltaSeconds * 1000.f);
    if (!Photo.snapShotActive)
    {
        PhotoSnapAccumulatorMs = 0.f;
    }
    for (int32 I = 0; I < Ticks && Photo.snapShotActive; ++I)
    {
        const sa::SnapShotFrame Frame = sa::SnapShotRender(Photo);
        if (Frame.freezeTime)
        {
            Timer.SetTimeScale(0.f);
        }
        if (Frame.resetTimeScale)
        {
            Timer.SetTimeScale(1.f); // CTimer::ResetTimeScale
        }
        PhotoFlashShade = Frame.flash ? Frame.shade : 0;
    }
    if (!Photo.snapShotActive)
    {
        PhotoFlashShade = 0;
    }
}

void ASaBootstrapGameMode::SavePhotoToGallery()
{
    // CFileMgr::SetDirMyDocuments, then the first "Gallery\gallery%d.jpg" that does not open.
    // Deviation (docs/notes/user-files.ru.md): the port's own user files, never the original's.
    const FString Root = SaUserFiles::Directory();
    const int32 Index = sa::FirstFreeGalleryIndex([&Root](std::int32_t I)
    {
        return IFileManager::Get().FileExists(*(Root / UTF8_TO_TCHAR(sa::GalleryFileName(I).c_str())));
    });
    const FString File = Root / UTF8_TO_TCHAR(sa::GalleryFileName(Index).c_str());
    if (!SaUserFiles::MayWrite(File, TEXT("the photograph")))
    {
        return;
    }
    UGameViewportClient* Viewport = GetWorld() ? GetWorld()->GetGameViewport() : nullptr;
    if (!Viewport)
    {
        UE_LOG(LogSaPhoto, Warning, TEXT("Photo: no game viewport, %s is not written."), *File);
        return;
    }
    // JPegCompressScreenToFile of the camera's raster: the frame without the HUD (CHud::Draw
    // returns while ms_bTakePhoto is set), grabbed when the next frame is drawn.
    PhotoPendingFile = File;
    if (!PhotoCaptureHandle.IsValid())
    {
        PhotoCaptureHandle = UGameViewportClient::OnScreenshotCaptured().AddUObject(this, &ASaBootstrapGameMode::PhotoCaptured);
    }
    FScreenshotRequest::RequestScreenshot(File, false, false);
}

void ASaBootstrapGameMode::PhotoCaptured(int32 Width, int32 Height, const TArray<FColor>& Pixels)
{
    UGameViewportClient::OnScreenshotCaptured().Remove(PhotoCaptureHandle);
    PhotoCaptureHandle.Reset();
    const FString File = MoveTemp(PhotoPendingFile);
    PhotoPendingFile.Reset();
    if (File.IsEmpty() || Pixels.Num() != Width * Height)
    {
        return;
    }
    IImageWrapperModule& Module = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
    const TSharedPtr<IImageWrapper> Jpeg = Module.CreateImageWrapper(EImageFormat::JPEG);
    TArray<FColor> Opaque = Pixels;
    for (FColor& C : Opaque)
    {
        C.A = 255;
    }
    if (!Jpeg || !Jpeg->SetRaw(Opaque.GetData(), Opaque.Num() * sizeof(FColor), Width, Height, ERGBFormat::BGRA, 8))
    {
        UE_LOG(LogSaPhoto, Warning, TEXT("Photo: the frame could not be encoded, %s is not written."), *File);
        return;
    }
    IFileManager::Get().MakeDirectory(*FPaths::GetPath(File), true);
    const TArray64<uint8>& Bytes = Jpeg->GetCompressed(85);
    if (FFileHelper::SaveArrayToFile(Bytes, *File))
    {
        UE_LOG(LogSaPhoto, Display, TEXT("Photo: %s written, %dx%d."), *File, Width, Height);
    }
    else
    {
        UE_LOG(LogSaPhoto, Warning, TEXT("Photo: %s could not be written."), *File);
    }
}

void ASaBootstrapGameMode::DrawPhotoFlash(UCanvas* Target) const
{
    // Render2DFXs: a full-screen polygon of colour (shade, shade, shade, shade) blended ONE/ONE.
    if (!Target || PhotoFlashShade == 0)
    {
        return;
    }
    // The byte colour as the frame buffer holds it (sRGB), added to the picture.
    const uint8 S = PhotoFlashShade;
    FCanvasTileItem Tile(FVector2D::ZeroVector, FVector2D(Target->SizeX, Target->SizeY), FLinearColor(FColor(S, S, S, S)));
    Tile.BlendMode = SE_BLEND_Additive;
    Target->DrawItem(Tile);
}
