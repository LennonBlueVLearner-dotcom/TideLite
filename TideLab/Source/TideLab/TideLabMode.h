#pragma once
#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "TideLabMode.generated.h"

class ACameraActor;
class ATideLiteShowcase;
struct FTideRunStats;

UCLASS()
class ATideLabMode : public AGameModeBase
{
    GENERATED_BODY()
public:
    ATideLabMode();
    virtual void StartPlay() override;
    virtual void Tick(float DeltaSeconds) override;

private:
    UPROPERTY() TObjectPtr<ACameraActor> LabCamera;
    UPROPERTY() TObjectPtr<ATideLiteShowcase> Sea;
    TSharedPtr<FTideRunStats> Stats;
    int32 Stage = 0;
    float Warmup = 10, Duration = 30;
    bool bShots = false, bTest = false, bFinished = false, bMute = false;
    double PhaseTime = 0;
    double PreviousUpdate = 0, LastContact = -1;
    int32 LastHand = 0, Strokes = 0, Alternations = 0;
    float LargestRise = 0, LargestDrop = 0, MaxFoam = 0;
    int32 ShotsTaken = 0, SignalUpdates = 0, TotalUpdates = 0, WrongKind = 0;
    bool bLeft = false, bRight = false, bEntry = false, bExit = false;
    void BeginStage();
    void MoveCamera();
    void Probe();
    void Finish();
};
