#include "SaGraphicsScreen.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/SizeBox.h"
#include "Components/Spacer.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Styling/CoreStyle.h"

namespace
{
// Flat colours of the port's own (sRGB as written), an amber accent on dark slate: nothing of the
// original game's art. The font is the engine's Roboto.
FLinearColor Srgb(uint8 R, uint8 G, uint8 B, uint8 A = 255)
{
    return FLinearColor::FromSRGBColor(FColor(R, G, B, A));
}
const FLinearColor ColAccent = Srgb(255, 154, 46);
const FLinearColor ColAccentSoft = Srgb(255, 154, 46, 40);
const FLinearColor ColDim = Srgb(0, 0, 0, 165);
const FLinearColor ColPanel = Srgb(16, 19, 24, 246);
const FLinearColor ColHeader = Srgb(22, 26, 33, 255);
const FLinearColor ColCard = Srgb(24, 29, 37, 255);
const FLinearColor ColButton = Srgb(36, 42, 52, 255);
const FLinearColor ColText = Srgb(237, 239, 242);
const FLinearColor ColMuted = Srgb(138, 147, 160);
const FLinearColor ColDisabled = Srgb(86, 92, 102);
const FLinearColor ColDark = Srgb(18, 18, 18);
const FLinearColor ColWarning = Srgb(255, 196, 92);

FSlateBrush Rounded(const FLinearColor& Colour, float Radius)
{
    FSlateBrush Brush;
    Brush.DrawAs = ESlateBrushDrawType::RoundedBox;
    Brush.TintColor = FSlateColor(Colour);
    Brush.OutlineSettings = FSlateBrushOutlineSettings(FVector4(Radius, Radius, Radius, Radius));
    Brush.OutlineSettings.RoundingType = ESlateBrushRoundingType::FixedRadius;
    return Brush;
}

FSlateFontInfo Font(const char* Style, int32 Size)
{
    return FCoreStyle::GetDefaultFontStyle(Style, Size);
}
}

TSharedRef<SWidget> USaGraphicsScreenWidget::RebuildWidget()
{
    if (WidgetTree && !WidgetTree->RootWidget)
    {
        Build();
    }
    return Super::RebuildWidget();
}

void USaGraphicsScreenWidget::Build()
{
    const auto NewText = [this](const FString& String, const FSlateFontInfo& FontInfo, const FLinearColor& Colour)
    {
        UTextBlock* Block = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
        Block->SetText(FText::FromString(String));
        Block->SetFont(FontInfo);
        Block->SetColorAndOpacity(FSlateColor(Colour));
        return Block;
    };
    const auto NewBorder = [this](const FSlateBrush& Brush, const FMargin& Padding)
    {
        UBorder* Border = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
        Border->SetBrush(Brush);
        Border->SetPadding(Padding);
        return Border;
    };
    const auto Line = [this](const FLinearColor& Colour, float Height)
    {
        USizeBox* Box = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
        Box->SetHeightOverride(Height);
        UBorder* Fill = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
        Fill->SetBrush(Rounded(Colour, 0.f));
        Box->AddChild(Fill);
        return Box;
    };

    UOverlay* Root = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass());
    WidgetTree->RootWidget = Root;

    // The game behind, dimmed (it is paused).
    UBorder* Shade = NewBorder(Rounded(ColDim, 0.f), FMargin(0.f));
    UOverlaySlot* ShadeSlot = Root->AddChildToOverlay(Shade);
    ShadeSlot->SetHorizontalAlignment(HAlign_Fill);
    ShadeSlot->SetVerticalAlignment(VAlign_Fill);

    USizeBox* Frame = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
    Frame->SetWidthOverride(1280.f);
    Frame->SetHeightOverride(780.f);
    UOverlaySlot* FrameSlot = Root->AddChildToOverlay(Frame);
    FrameSlot->SetHorizontalAlignment(HAlign_Center);
    FrameSlot->SetVerticalAlignment(VAlign_Center);
    UBorder* PanelBorder = NewBorder(Rounded(ColPanel, 14.f), FMargin(0.f));
    Frame->AddChild(PanelBorder);
    UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
    PanelBorder->SetContent(Column);

    // Header: the title, the Original/Modern switch, the live frame time.
    {
        UBorder* Head = NewBorder(Rounded(ColHeader, 14.f), FMargin(36.f, 24.f, 36.f, 20.f));
        Column->AddChildToVerticalBox(Head);
        UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
        Head->SetContent(Row);
        UVerticalBox* Titles = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
        Titles->AddChildToVerticalBox(NewText(TEXT("SA-UNREAL  ·  SETTINGS"), Font("Bold", 10), ColAccent));
        Titles->AddChildToVerticalBox(NewText(TEXT("Graphics"), Font("Bold", 28), ColText));
        UHorizontalBoxSlot* TitlesSlot = Row->AddChildToHorizontalBox(Titles);
        TitlesSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
        TitlesSlot->SetVerticalAlignment(VAlign_Center);
        UVerticalBox* Right = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
        UHorizontalBoxSlot* RightSlot = Row->AddChildToHorizontalBox(Right);
        RightSlot->SetVerticalAlignment(VAlign_Center);
        ModeBox = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
        UVerticalBoxSlot* ModeSlot = Right->AddChildToVerticalBox(ModeBox);
        ModeSlot->SetHorizontalAlignment(HAlign_Right);
        LiveText = NewText(TEXT(""), Font("Regular", 10), ColMuted);
        UVerticalBoxSlot* LiveSlot = Right->AddChildToVerticalBox(LiveText);
        LiveSlot->SetHorizontalAlignment(HAlign_Right);
        LiveSlot->SetPadding(FMargin(0.f, 8.f, 2.f, 0.f));
    }
    Column->AddChildToVerticalBox(Line(ColAccent, 2.f));

    // The category tabs.
    {
        TabBox = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
        UVerticalBoxSlot* TabSlot = Column->AddChildToVerticalBox(TabBox);
        TabSlot->SetPadding(FMargin(28.f, 14.f, 28.f, 6.f));
    }

    // The rows and the selected option's details.
    {
        UHorizontalBox* Body = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
        UVerticalBoxSlot* BodySlot = Column->AddChildToVerticalBox(Body);
        BodySlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
        BodySlot->SetPadding(FMargin(28.f, 8.f, 28.f, 8.f));
        RowBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
        UHorizontalBoxSlot* RowsSlot = Body->AddChildToHorizontalBox(RowBox);
        FSlateChildSize RowsSize(ESlateSizeRule::Fill);
        RowsSize.Value = 0.62f;
        RowsSlot->SetSize(RowsSize);
        UBorder* Details = NewBorder(Rounded(ColCard, 10.f), FMargin(26.f, 22.f));
        UHorizontalBoxSlot* DetailsSlot = Body->AddChildToHorizontalBox(Details);
        FSlateChildSize DetailsSize(ESlateSizeRule::Fill);
        DetailsSize.Value = 0.38f;
        DetailsSlot->SetSize(DetailsSize);
        DetailsSlot->SetPadding(FMargin(24.f, 0.f, 0.f, 0.f));
        UVerticalBox* DetailColumn = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
        Details->SetContent(DetailColumn);
        DetailTitle = NewText(TEXT(""), Font("Bold", 17), ColText);
        DetailTitle->SetAutoWrapText(true);
        DetailColumn->AddChildToVerticalBox(DetailTitle);
        DetailBody = NewText(TEXT(""), Font("Regular", 13), ColText);
        DetailBody->SetAutoWrapText(true);
        UVerticalBoxSlot* BodyTextSlot = DetailColumn->AddChildToVerticalBox(DetailBody);
        BodyTextSlot->SetPadding(FMargin(0.f, 12.f, 0.f, 0.f));
        DetailLines = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
        UVerticalBoxSlot* LinesSlot = DetailColumn->AddChildToVerticalBox(DetailLines);
        LinesSlot->SetPadding(FMargin(0.f, 18.f, 0.f, 0.f));
    }

    // The status line, the buttons and the keys.
    {
        StatusText = NewText(TEXT(""), Font("Regular", 12), ColMuted);
        UVerticalBoxSlot* StatusSlot = Column->AddChildToVerticalBox(StatusText);
        StatusSlot->SetPadding(FMargin(36.f, 2.f, 36.f, 8.f));
        UBorder* Foot = NewBorder(Rounded(ColHeader, 14.f), FMargin(36.f, 16.f));
        Column->AddChildToVerticalBox(Foot);
        UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
        Foot->SetContent(Row);
        ButtonBox = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
        UHorizontalBoxSlot* ButtonsSlot = Row->AddChildToHorizontalBox(ButtonBox);
        ButtonsSlot->SetVerticalAlignment(VAlign_Center);
        USpacer* Gap = WidgetTree->ConstructWidget<USpacer>(USpacer::StaticClass());
        UHorizontalBoxSlot* GapSlot = Row->AddChildToHorizontalBox(Gap);
        GapSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
        HintText = NewText(TEXT(""), Font("Regular", 10), ColMuted);
        HintText->SetJustification(ETextJustify::Right);
        UHorizontalBoxSlot* HintSlot = Row->AddChildToHorizontalBox(HintText);
        HintSlot->SetVerticalAlignment(VAlign_Center);
    }

    // "Apply the changes?" over everything.
    {
        ConfirmLayer = NewBorder(Rounded(ColDim, 0.f), FMargin(0.f));
        ConfirmLayer->SetHorizontalAlignment(HAlign_Center);
        ConfirmLayer->SetVerticalAlignment(VAlign_Center);
        UOverlaySlot* LayerSlot = Root->AddChildToOverlay(ConfirmLayer);
        LayerSlot->SetHorizontalAlignment(HAlign_Fill);
        LayerSlot->SetVerticalAlignment(VAlign_Fill);
        UBorder* Box = NewBorder(Rounded(ColCard, 12.f), FMargin(36.f, 28.f));
        ConfirmLayer->SetContent(Box);
        UVerticalBox* Inner = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
        Box->SetContent(Inner);
        Inner->AddChildToVerticalBox(NewText(TEXT("Apply the changes?"), Font("Bold", 18), ColText));
        UVerticalBoxSlot* SubSlot = Inner->AddChildToVerticalBox(
            NewText(TEXT("Some graphics options were changed and not applied."), Font("Regular", 12), ColMuted));
        SubSlot->SetPadding(FMargin(0.f, 8.f, 0.f, 20.f));
        ConfirmButtons = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
        Inner->AddChildToVerticalBox(ConfirmButtons);
        ConfirmLayer->SetVisibility(ESlateVisibility::Collapsed);
    }
}

void USaGraphicsScreenWidget::Show(const FSaGraphicsScreenView& View)
{
    if (!WidgetTree || !WidgetTree->RootWidget)
    {
        Build();
    }
    const auto NewText = [this](const FString& String, const FSlateFontInfo& FontInfo, const FLinearColor& Colour)
    {
        UTextBlock* Block = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
        Block->SetText(FText::FromString(String));
        Block->SetFont(FontInfo);
        Block->SetColorAndOpacity(FSlateColor(Colour));
        return Block;
    };
    const auto Pill = [&](const FString& Label, bool bOn, bool bStrong, const FMargin& Padding)
    {
        UBorder* Border = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
        Border->SetBrush(Rounded(bOn ? ColAccent : (bStrong ? ColButton : FLinearColor::Transparent), 6.f));
        Border->SetPadding(Padding);
        Border->SetContent(NewText(Label, Font("Bold", 12), bOn ? ColDark : ColMuted));
        return Border;
    };

    ModeBox->ClearChildren();
    {
        UBorder* Track = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
        Track->SetBrush(Rounded(ColButton, 8.f));
        Track->SetPadding(FMargin(4.f));
        UHorizontalBox* Both = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
        Both->AddChildToHorizontalBox(Pill(TEXT("ORIGINAL"), !View.bModern, false, FMargin(16.f, 7.f)));
        Both->AddChildToHorizontalBox(Pill(TEXT("MODERN"), View.bModern, false, FMargin(16.f, 7.f)));
        Track->SetContent(Both);
        ModeBox->AddChildToHorizontalBox(Track);
    }
    LiveText->SetText(FText::FromString(View.Live));

    TabBox->ClearChildren();
    TabBox->AddChildToHorizontalBox(Pill(TEXT("Q  LB"), false, true, FMargin(8.f, 4.f)))->SetVerticalAlignment(VAlign_Center);
    for (int32 Index = 0; Index < View.Tabs.Num(); ++Index)
    {
        const bool bOn = Index == View.Tab;
        UVerticalBox* Tab = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
        Tab->AddChildToVerticalBox(NewText(View.Tabs[Index], Font(bOn ? "Bold" : "Regular", 13), bOn ? ColText : ColMuted));
        USizeBox* Under = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
        Under->SetHeightOverride(3.f);
        UBorder* UnderFill = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
        UnderFill->SetBrush(Rounded(bOn ? ColAccent : FLinearColor::Transparent, 1.5f));
        Under->AddChild(UnderFill);
        UVerticalBoxSlot* UnderSlot = Tab->AddChildToVerticalBox(Under);
        UnderSlot->SetPadding(FMargin(0.f, 6.f, 0.f, 0.f));
        UHorizontalBoxSlot* ItemSlot = TabBox->AddChildToHorizontalBox(Tab);
        ItemSlot->SetPadding(FMargin(18.f, 0.f));
        ItemSlot->SetVerticalAlignment(VAlign_Center);
    }
    TabBox->AddChildToHorizontalBox(Pill(TEXT("E  RB"), false, true, FMargin(8.f, 4.f)))->SetVerticalAlignment(VAlign_Center);

    RowBox->ClearChildren();
    for (const FSaGraphicsScreenView::FRow& Row : View.Rows)
    {
        UBorder* Back = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
        Back->SetBrush(Rounded(Row.bSelected ? ColAccentSoft : FLinearColor::Transparent, 8.f));
        Back->SetPadding(FMargin(16.f, 8.f));
        UHorizontalBox* Line = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
        Back->SetContent(Line);
        // The selection's bar on the left.
        USizeBox* Bar = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
        Bar->SetWidthOverride(3.f);
        Bar->SetHeightOverride(20.f);
        UBorder* BarFill = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
        BarFill->SetBrush(Rounded(Row.bSelected ? ColAccent : FLinearColor::Transparent, 1.5f));
        Bar->AddChild(BarFill);
        UHorizontalBoxSlot* BarSlot = Line->AddChildToHorizontalBox(Bar);
        BarSlot->SetVerticalAlignment(VAlign_Center);
        BarSlot->SetPadding(FMargin(0.f, 0.f, 14.f, 0.f));
        const FLinearColor LabelColour = !Row.bEnabled ? ColDisabled : (Row.bSelected ? ColText : Srgb(200, 205, 212));
        UHorizontalBoxSlot* LabelSlot = Line->AddChildToHorizontalBox(NewText(Row.Label, Font("Regular", 14), LabelColour));
        LabelSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
        LabelSlot->SetVerticalAlignment(VAlign_Center);
        const bool bArrows = Row.bSelected && Row.bEnabled;
        UHorizontalBoxSlot* LeftSlot = Line->AddChildToHorizontalBox(NewText(TEXT("<"), Font("Bold", 14), bArrows ? ColAccent : FLinearColor::Transparent));
        LeftSlot->SetVerticalAlignment(VAlign_Center);
        USizeBox* ValueBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
        ValueBox->SetWidthOverride(190.f);
        UTextBlock* Value = NewText(Row.Value + (Row.bChanged ? TEXT("  •") : TEXT("")), Font(Row.bSelected ? "Bold" : "Regular", 14),
            !Row.bEnabled ? ColDisabled : (Row.bChanged ? ColAccent : ColText));
        Value->SetJustification(ETextJustify::Center);
        ValueBox->AddChild(Value);
        UHorizontalBoxSlot* ValueSlot = Line->AddChildToHorizontalBox(ValueBox);
        ValueSlot->SetVerticalAlignment(VAlign_Center);
        UHorizontalBoxSlot* RightSlot = Line->AddChildToHorizontalBox(NewText(TEXT(">"), Font("Bold", 14), bArrows ? ColAccent : FLinearColor::Transparent));
        RightSlot->SetVerticalAlignment(VAlign_Center);
        USizeBox* NoteBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
        NoteBox->SetWidthOverride(92.f);
        UTextBlock* Note = NewText(Row.Note, Font("Regular", 10), ColMuted);
        Note->SetJustification(ETextJustify::Right);
        NoteBox->AddChild(Note);
        UHorizontalBoxSlot* NoteSlot = Line->AddChildToHorizontalBox(NoteBox);
        NoteSlot->SetVerticalAlignment(VAlign_Center);
        UVerticalBoxSlot* RowSlot = RowBox->AddChildToVerticalBox(Back);
        RowSlot->SetPadding(FMargin(0.f, 1.f));
        if (Row.bSeparatorAfter)
        {
            USizeBox* Sep = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
            Sep->SetHeightOverride(1.f);
            UBorder* SepFill = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
            SepFill->SetBrush(Rounded(ColButton, 0.f));
            Sep->AddChild(SepFill);
            UVerticalBoxSlot* SepSlot = RowBox->AddChildToVerticalBox(Sep);
            SepSlot->SetPadding(FMargin(16.f, 8.f));
        }
    }

    DetailTitle->SetText(FText::FromString(View.DetailTitle));
    DetailBody->SetText(FText::FromString(View.DetailBody));
    DetailLines->ClearChildren();
    for (const FString& Line : View.DetailLines)
    {
        UTextBlock* Block = NewText(Line, Font("Regular", 11), ColMuted);
        Block->SetAutoWrapText(true);
        UVerticalBoxSlot* ItemSlot = DetailLines->AddChildToVerticalBox(Block);
        ItemSlot->SetPadding(FMargin(0.f, 3.f));
    }

    StatusText->SetText(FText::FromString(View.Status));
    StatusText->SetColorAndOpacity(FSlateColor(View.bStatusWarning ? ColWarning : ColMuted));

    ButtonBox->ClearChildren();
    for (int32 Index = 0; Index < View.Buttons.Num(); ++Index)
    {
        UHorizontalBoxSlot* ItemSlot = ButtonBox->AddChildToHorizontalBox(Pill(View.Buttons[Index], Index == View.ColButton, true, FMargin(22.f, 10.f)));
        ItemSlot->SetPadding(FMargin(0.f, 0.f, 10.f, 0.f));
    }
    HintText->SetText(FText::FromString(View.Hints));

    ConfirmLayer->SetVisibility(View.bConfirming ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
    ConfirmButtons->ClearChildren();
    const TCHAR* const Choices[] = {TEXT("Apply"), TEXT("Discard"), TEXT("Cancel")};
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(Choices); ++Index)
    {
        UHorizontalBoxSlot* ItemSlot = ConfirmButtons->AddChildToHorizontalBox(Pill(Choices[Index], Index == View.ConfirmChoice, true, FMargin(22.f, 10.f)));
        ItemSlot->SetPadding(FMargin(0.f, 0.f, 10.f, 0.f));
    }
}
