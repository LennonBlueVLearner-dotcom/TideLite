#include "TideLiteSourceComponent.h"
#include "TideLiteOcean.h"
#include "EngineUtils.h"

UTideLiteSourceComponent::UTideLiteSourceComponent()
{
    PrimaryComponentTick.bCanEverTick = false;
    bAutoActivate = true;
}

void UTideLiteSourceComponent::BeginPlay()
{
    Super::BeginPlay();
    ATideLiteOcean* Target = Ocean.Get();
    if (!IsValid(Target))
    {
        TActorIterator<ATideLiteOcean> It(GetWorld());
        Target = It ? *It : nullptr;
    }
    BindOcean(Target);
}

void UTideLiteSourceComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    BindOcean(nullptr);
    Super::EndPlay(EndPlayReason);
}

void UTideLiteSourceComponent::BindOcean(ATideLiteOcean* NewOcean)
{
    if (IsValid(Ocean)) Ocean->RemoveSource(this);
    Ocean = NewOcean;
    ResetHistory();
    if (IsValid(Ocean)) Ocean->AddSource(this);
}

void UTideLiteSourceComponent::ResetHistory()
{
    Track = tide::Tracker{};
}
