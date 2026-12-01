// The game mode's gang tags (CTagManager, TagManager.h; docs/notes/story.ru.md): the tag
// buildings of the map, read once when a script or the spray can first asks for them.
#include "SaBootstrapGameMode.h"

#include "MapData.h"
#include "Placement.h"
#include "TagManager.h"
#include "SaScenarioSequence.h"
#include "SaWorldStreamer.h"

#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaTags, Log, All);

namespace {

bool ReadTagContent(const FString& Root, const FString& Logical, TArray<uint8>& Bytes)
{
    return FFileHelper::LoadFileToArray(Bytes, *FPaths::Combine(Root, Logical), FILEREAD_Silent);
}

std::string TagText(const TArray<uint8>& Bytes)
{
    return std::string(reinterpret_cast<const char*>(Bytes.GetData()), Bytes.Num());
}

}

// CEntity::SetModelIndex adds a building whose model has the IDE flag IS_TAG to CTagManager
// (AddTag, 0x49CC90) when the IPL is loaded: the base IPLs of the level files in order, then
// the stream IPLs (maps/streaming.json order). The exe's order of the two is the IPL store's;
// it only decides which of two equally near tags GetNearestTag returns.
sa::TagManager& ASaBootstrapGameMode::Tags()
{
    if (bTagsLoaded)
    {
        return TagList;
    }
    bTagsLoaded = true;
    TagList.Init();
    FString Root;
    if (!FParse::Value(SaCommandLine(), TEXT("SaContentRoot="), Root))
    {
        return TagList;
    }
    std::vector<sa::LevelDirective> Directives;
    for (const TCHAR* Level : {TEXT("maps/default.dat"), TEXT("maps/gta.dat")})
    {
        TArray<uint8> Bytes;
        if (ReadTagContent(Root, Level, Bytes))
        {
            const auto Parsed = sa::ParseLevelFile(TagText(Bytes));
            Directives.insert(Directives.end(), Parsed.begin(), Parsed.end());
        }
    }
    std::vector<sa::IdeModel> Models;
    for (const auto& Directive : Directives)
    {
        TArray<uint8> Bytes;
        if (Directive.keyword == "IDE" && ReadTagContent(Root, UTF8_TO_TCHAR(Directive.path.c_str()), Bytes))
        {
            sa::ParseIde(TagText(Bytes), Models);
        }
    }
    TSet<int32> TagModels;
    for (const sa::IdeModel& Model : Models)
    {
        if (Model.flags & sa::kIdeIsTag)
        {
            TagModels.Add(Model.id);
        }
    }
    TArray<FString> Ipls;
    for (const auto& Directive : Directives)
    {
        if (Directive.keyword == "IPL")
        {
            Ipls.Add(UTF8_TO_TCHAR(Directive.path.c_str()));
        }
    }
    TArray<uint8> StreamBytes;
    if (ReadTagContent(Root, TEXT("maps/streaming.json"), StreamBytes))
    {
        FString StreamText;
        FFileHelper::BufferToString(StreamText, StreamBytes.GetData(), StreamBytes.Num());
        TArray<FString> Resources;
        StreamText.ParseIntoArray(Resources, TEXT("\""));
        for (const FString& Resource : Resources)
        {
            if (Resource.EndsWith(TEXT(".ipl"), ESearchCase::IgnoreCase))
            {
                Ipls.Add(Resource);
            }
        }
    }
    int32 Dropped = 0;
    for (const FString& Ipl : Ipls)
    {
        TArray<uint8> Bytes;
        sa::IplFile File;
        if (!ReadTagContent(Root, Ipl, Bytes) || !sa::ParseIpl(std::span<const std::uint8_t>(Bytes.GetData(), Bytes.Num()), File))
        {
            continue;
        }
        for (const sa::IplInstance& Instance : File.instances)
        {
            if (TagModels.Contains(Instance.model))
            {
                const sa::Matrix M =
                    sa::EntityMatrixFromIpl(Instance.qx, Instance.qy, Instance.qz, Instance.qw, Instance.flags, Instance.position);
                Dropped += TagList.AddTag(M.position, M.forward, Instance.model) ? 0 : 1;
            }
        }
    }
    UE_LOG(LogSaTags, Display, TEXT("Tags: %d tag buildings of %d tag models%s."), static_cast<int32>(TagList.tags.size()),
        TagModels.Num(), Dropped ? *FString::Printf(TEXT(", %d past CTagManager's 150 left out"), Dropped) : TEXT(""));
    return TagList;
}

// CTagManager::RenderTagForPC (0x49CE40): the tag atomic's materials[1] (the Grove layer over
// the rival gang's tag) gets the colour alpha (u8)((alpha * alpha) / 255) of the atomic's user
// value, which CTagManager::SetAlpha writes with the tag's alpha. A new game starts every tag at
// 0 (AddTag), so the layer is invisible until the spray can or SET_TAG_STATUS_IN_AREA raise it
// (bug 287: the map's model drew it opaque). The tags are read on the first frame for this.
void ASaBootstrapGameMode::DrawTags()
{
    if (!Streamer)
    {
        static TSaPerRun<bool> bLogged;
        UE_CLOG(!bLogged, LogSaTags, Display, TEXT("Tags: no world streamer; the tags draw as the map has them."));
        bLogged = true;
        return;
    }
    const sa::TagManager& List = Tags();
    if (TagDrawnAlpha.Num() != static_cast<int32>(List.tags.size()))
    {
        TagDrawnAlpha.Init(-1, static_cast<int32>(List.tags.size()));
    }
    for (int32 Index = 0; Index < TagDrawnAlpha.Num(); ++Index)
    {
        const sa::TagDesc& Tag = List.tags[static_cast<std::size_t>(Index)];
        if (TagDrawnAlpha[Index] == Tag.alpha)
        {
            continue;
        }
        TagDrawnAlpha[Index] = Tag.alpha;
        const std::uint32_t Material = (static_cast<std::uint32_t>(Tag.alpha) * Tag.alpha) / 255u;
        Streamer->SetLayerAlpha(Tag.hostId, Tag.position, static_cast<float>(Material) / 255.f);
    }
    Streamer->ResolveLayerSpots();
}

// CGarages::TriggerMessage of CTagManager::SetAlpha: not ported (as for the pickups); the log
// says what it would show.
void ASaBootstrapGameMode::ShowTagMessage(const sa::TagMessage& Message)
{
    if (!Message.show)
    {
        return;
    }
    if (Message.all)
    {
        UE_LOG(LogSaTags, Display, TEXT("Tags: TAG_ALL (CGarages::TriggerMessage not ported)."));
    }
    else
    {
        UE_LOG(LogSaTags, Display, TEXT("Tags: TAG_ONE %d of %d (CGarages::TriggerMessage not ported)."), Message.tagged,
            Message.total);
    }
}
