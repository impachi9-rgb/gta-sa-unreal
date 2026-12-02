#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"

#include "SaGraphicsScreen.generated.h"

class UBorder;
class UHorizontalBox;
class UTextBlock;
class UVerticalBox;

// What the modern graphics screen shows (docs/notes/graphics-settings.ru.md); FSaGraphicsOptions
// fills it from sa::gfx::ScreenModel every time something changes.
struct FSaGraphicsScreenView
{
    struct FRow
    {
        FString Label;
        FString Value;
        FString Note;
        bool bSelected = false;
        bool bEnabled = true;
        bool bChanged = false;   // differs from what is applied
        bool bSeparatorAfter = false;
    };
    bool bModern = true;
    FString Live;
    TArray<FString> Tabs;
    int32 Tab = 0;
    TArray<FRow> Rows;
    FString DetailTitle;
    FString DetailBody;
    TArray<FString> DetailLines;
    FString Status;
    bool bStatusWarning = false;
    TArray<FString> Buttons;
    int32 Button = -1;          // the selected button, -1 when the buttons are not selected
    bool bConfirming = false;
    int32 ConfirmChoice = 0;    // Apply, Discard, Cancel
    FString Hints;
};

// The modern graphics screen: a UMG widget built in code (no assets: the engine's own Roboto
// font and flat colours, nothing of the original game). It only draws: the keyboard and the pad
// reach the screen through FSaGraphicsOptions, which keeps the game paused while it is open.
UCLASS()
class USaGraphicsScreenWidget : public UUserWidget
{
    GENERATED_BODY()

public:
    void Show(const FSaGraphicsScreenView& View);

protected:
    virtual TSharedRef<SWidget> RebuildWidget() override;

private:
    void Build();

    UPROPERTY() TObjectPtr<UHorizontalBox> ModeBox;
    UPROPERTY() TObjectPtr<UTextBlock> LiveText;
    UPROPERTY() TObjectPtr<UHorizontalBox> TabBox;
    UPROPERTY() TObjectPtr<UVerticalBox> RowBox;
    UPROPERTY() TObjectPtr<UTextBlock> DetailTitle;
    UPROPERTY() TObjectPtr<UTextBlock> DetailBody;
    UPROPERTY() TObjectPtr<UVerticalBox> DetailLines;
    UPROPERTY() TObjectPtr<UTextBlock> StatusText;
    UPROPERTY() TObjectPtr<UHorizontalBox> ButtonBox;
    UPROPERTY() TObjectPtr<UTextBlock> HintText;
    UPROPERTY() TObjectPtr<UBorder> ConfirmLayer;
    UPROPERTY() TObjectPtr<UHorizontalBox> ConfirmButtons;
};
