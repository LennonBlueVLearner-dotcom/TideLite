#include "TideLabMode.h"
#include "TideLiteShowcase.h"
#include "TideLiteSourceComponent.h"
#include "TideRunStats.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInterface.h"
#include "UnrealClient.h"

namespace
{
const TCHAR* const BenchLabels[] = {TEXT("baseline"), TEXT("ambient"), TEXT("economy"), TEXT("balanced"), TEXT("detail")};
const TCHAR* const ProbeLabels[] = {TEXT("overview"), TEXT("boat"), TEXT("dolphin"), TEXT("crate"), TEXT("swimmer")};
}

ATideLabMode::ATideLabMode()
{
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.bStartWithTickEnabled = true;
    PrimaryActorTick.TickGroup = TG_PostUpdateWork;
    DefaultPawnClass = nullptr;
    HUDClass = nullptr;
}

void ATideLabMode::StartPlay()
{
    Super::StartPlay();
    const TCHAR* Cmd = FCommandLine::Get();
    bShots = FParse::Param(Cmd,TEXT("TideShots"));
    bMute = bShots && FParse::Param(Cmd,TEXT("TideNoWake"));
    if (bShots)
    {
        UE_LOG(LogTemp,Display,TEXT("TIDELITE_CAPTURE mute=%d fixed=%d dt=%.8f"),
            int(bMute),int(FApp::UseFixedTimeStep()),FApp::GetFixedDeltaTime());
    }
    bTest = !bShots && (FParse::Param(Cmd,TEXT("TideBench")) || PLATFORM_ANDROID);
    FParse::Value(Cmd,TEXT("TideWarmup="),Warmup);
    FParse::Value(Cmd,TEXT("TideSeconds="),Duration);
    Warmup = FMath::Clamp(Warmup,0.f,300.f);
    Duration = FMath::Clamp(Duration,1.f,1800.f);
    LabCamera = GetWorld()->SpawnActor<ACameraActor>();
    LabCamera->GetCameraComponent()->bConstrainAspectRatio = false;
    LabCamera->GetCameraComponent()->SetFieldOfView(61);
    if (APlayerController* PC=GetWorld()->GetFirstPlayerController())
    {
        PC->bAutoManageActiveCameraTarget=false;
        PC->SetViewTarget(LabCamera);
    }
    if (bTest)
    {
        Stats = MakeShared<FTideRunStats>();
        UE_LOG(LogTemp,Display,TEXT("TIDELITE_START warmup=%.2f duration=%.2f platform=%s"),
            double(Warmup),double(Duration), ANSI_TO_TCHAR(FPlatformProperties::PlatformName()));
    }
    BeginStage();
}

void ATideLabMode::BeginStage()
{
    if (Sea) Sea->Destroy();
    Sea = GetWorld()->SpawnActorDeferred<ATideLiteShowcase>(
        ATideLiteShowcase::StaticClass(), FTransform::Identity, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
    Sea->WaterMaterial = LoadObject<UMaterialInterface>(nullptr, FParse::Param(FCommandLine::Get(),TEXT("TideSimple"))
        ? TEXT("/Game/TideLite/M_TideLite.M_TideLite") : TEXT("/Game/TideLite/M_TideLiteSurf.M_TideLiteSurf"));
    Sea->PropMaterial = LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/TideLite/M_TideLiteProps.M_TideLiteProps"));
    if (!Sea->WaterMaterial || !Sea->PropMaterial)
    {
        UE_LOG(LogTemp,Error,TEXT("TIDELITE_FAILED missing materials. Run Tools/create_mobile_material.py."));
        bFinished=true;
        if (bShots || bTest) FPlatformMisc::RequestExitWithStatus(false,2);
        return;
    }
    Sea->bMeasureUpdate = bTest || bShots;
    if (bTest)
    {
        Sea->bPropsOnly = Stage==0;
        Sea->FeedbackMask = Stage<2 ? 0 : 15;
        Sea->Tier = Stage==4 ? ETideLiteTier::Detail : Stage==3 ? ETideLiteTier::Balanced : ETideLiteTier::Economy;
        Stats->Reset(BenchLabels[Stage], Warmup, Duration);
    }
    else if (bShots)
    {
        PhaseTime = PreviousUpdate = 0;
        LastContact = -1;
        LastHand = Strokes = Alternations = 0;
        LargestDrop = LargestRise = MaxFoam = 0;
        TotalUpdates = SignalUpdates = ShotsTaken = WrongKind = 0;
        bLeft = bRight = bEntry = bExit = false;
        Sea->Tier = ETideLiteTier::Economy;
        Sea->FeedbackMask = Stage ? uint8(1 << (Stage-1)) : 15;
        Sea->bHideInactiveProps = Stage>0;
        if (Stage>0) Sea->HeightScale=0;
    }
    Sea->FinishSpawning(FTransform::Identity);
    if (bMute)
    {
        TInlineComponentArray<UTideLiteSourceComponent*> Markers(Sea.Get());
        for (UTideLiteSourceComponent* Source : Markers) Source->BindOcean(nullptr);
    }
    MoveCamera();
    UE_LOG(LogTemp,Display,TEXT("TIDELITE_STAGE %s side=%d mask=%d"),
        bTest ? BenchLabels[Stage] : ProbeLabels[Stage],Sea->GetSimulation().side,int(Sea->FeedbackMask));
}

void ATideLabMode::MoveCamera()
{
    FVector Aim(0,0,0);
    double Distance=2110;
    if (bShots && Stage)
    {
        const double Distances[]={0,985,785,500,470};
        Aim=Sea->PropPosition(Stage-1);
        Aim.Z=Stage==2 ? 45 : 0;
        Distance=Distances[Stage];
    }
    const FVector Offset=FVector(.10,.61,.79).GetSafeNormal()*Distance;
    LabCamera->SetActorLocationAndRotation(Aim+Offset,(-Offset).Rotation());
}

void ATideLabMode::Probe()
{
    // Read UE's actual mesh on isolated, flat-water trials. No scanning during benchmarking.
    const tide::Ocean& Sim = Sea->GetSimulation();
    if (Stage && Sea->LastUpdateUs>=0)
    {
        ++TotalUpdates;
        for (int32 J=0; J<4; ++J)
            if (J!=Stage-1 && Sim.stats.drawn[J]) ++WrongKind;
        const FProcMeshSection* Section=Sea->Surface->GetProcMeshSection(0);
        if (Section)
        {
            float Peak=0;
            bool L=false,R=false;
            const FVector P=Sea->PropPosition(Stage-1)-Sea->GetActorLocation();
            const tide::Event* Wake=nullptr;
            for (int32 J=0;J<Sim.used;++J)
            {
                const tide::Event& E=Sim.events[J];
                if (E.kind==tide::Boat && (!Wake || Wake->age>E.age)) Wake=&E;
                if (!((Stage==2 && E.kind==tide::Dolphin) || (Stage==4 && E.kind==tide::Swimmer))) continue;
                // An event may be born partway through this simulation step. Never count
                // the same event again even if its initial age was exactly zero.
                const double Birth=PhaseTime-E.age;
                if (Birth<PreviousUpdate-.0001 || Birth<=LastContact+.0001) continue;
                LastContact=Birth;
                float High=0,Low=0;
                int32 Samples=0;
                const double Radius=E.size+E.age*E.speed;
                for (const FProcMeshVertex& Vtx : Section->ProcVertexBuffer)
                {
                    const double X=Vtx.Position.X*.01-E.x, Y=Vtx.Position.Y*.01-E.y;
                    if (FMath::Abs(FMath::Sqrt(X*X+Y*Y)-Radius)>.55*Sim.config.step) continue;
                    High=FMath::Max(High,float(Vtx.Position.Z));
                    Low=FMath::Min(Low,float(Vtx.Position.Z));
                    ++Samples;
                }
                if (Stage==2)
                {
                    const bool bLanding=E.amplitude>0;
                    const bool bSignal=Sim.stats.drawn[tide::Dolphin]>0 && (bLanding ? High>=.1f : Low<=-.1f);
                    if (bLanding) bEntry|=bSignal;
                    else bExit|=bSignal;
                    UE_LOG(LogTemp,Display,TEXT("TIDELITE_CONTACT dolphin action=%s time=%.4f samples=%d crest_cm=%.3f trough_cm=%.3f signal=%d"),
                        bLanding ? TEXT("entry") : TEXT("exit"),Birth,Samples,double(High),double(Low),int(bSignal));
                }
                else
                {
                    const float Cross=E.dx*(E.y-float(P.Y*.01))-E.dy*(E.x-float(P.X*.01));
                    const int32 Hand=Cross<-.15f ? -1 : Cross>.15f ? 1 : 0;
                    const bool bSignal=Sim.stats.drawn[tide::Swimmer]>0 && High>=.1f;
                    ++Strokes;
                    if (Hand && LastHand==-Hand) ++Alternations;
                    LastHand=Hand;
                    bLeft |= Hand<0 && bSignal;
                    bRight |= Hand>0 && bSignal;
                    UE_LOG(LogTemp,Display,TEXT("TIDELITE_CONTACT swimmer time=%.4f hand=%s strokes=%d alternations=%d samples=%d crest_cm=%.3f signal=%d"),
                        Birth,Hand<0 ? TEXT("left") : Hand>0 ? TEXT("right") : TEXT("unknown"),
                        Strokes,Alternations,Samples,double(High),int(bSignal));
                }
            }
            for (const FProcMeshVertex& Vertex : Section->ProcVertexBuffer)
            {
                const float Z=float(Vertex.Position.Z);
                LargestRise=FMath::Max(LargestRise,Z);
                LargestDrop=FMath::Min(LargestDrop,Z);
                MaxFoam=FMath::Max(MaxFoam,Vertex.Color.B/255.f);
                Peak=FMath::Max(Peak,FMath::Abs(Z));
                if (Wake && Z>.3f)
                {
                    const FVector D=(Vertex.Position-P)*.01;
                    const double U=Wake->dx*D.X+Wake->dy*D.Y;
                    const double V=Wake->dx*D.Y-Wake->dy*D.X;
                    if (U<-.8 && U>-3.5) { L|=V<-.25; R|=V>.25; }
                }
            }
            if (Stage==1 && L && R) bLeft=bRight=true;
            if (Peak>=.1f) ++SignalUpdates;
        }
        PreviousUpdate=PhaseTime;
    }
    const double First[]={5.60,1.92,.47,3.22,1.72};
    if (!FScreenshotRequest::IsScreenshotRequested() &&
        ((ShotsTaken==0 && PhaseTime>=First[Stage]) || (Stage==2 && ShotsTaken==1 && PhaseTime>=1.85)
        || (Stage==2 && ShotsTaken==2 && PhaseTime>=2.13)))
    {
        const FString Name=FString::Printf(TEXT("%s_%s_%d.png"),bMute ? TEXT("Still") : TEXT("Tide"),ProbeLabels[Stage],ShotsTaken);
        FScreenshotRequest::RequestScreenshot(Name,false,false);
        ++ShotsTaken;
    }
    if (PhaseTime>=(Stage ? 5.0 : 6.4) && !FScreenshotRequest::IsScreenshotRequested())
    {
        UE_LOG(LogTemp,Display,TEXT("TIDELITE_PROBE %s frames=%d signal=%d wrong=%d crest_cm=%.3f trough_cm=%.3f foam=%.3f left=%d right=%d exit=%d entry=%d shots=%d"),
            ProbeLabels[Stage],TotalUpdates,SignalUpdates,WrongKind,double(LargestRise),double(LargestDrop),
            double(MaxFoam),int(bLeft),int(bRight),int(bExit),int(bEntry),ShotsTaken);
        if (++Stage<5) BeginStage();
        else Finish();
    }
}

void ATideLabMode::Finish()
{
    bFinished=true;
    if (bTest) { UE_LOG(LogTemp,Display,TEXT("TIDELITE_DONE")); }
    else { UE_LOG(LogTemp,Display,TEXT("TIDELITE_PROBE_DONE")); }
    if (!PLATFORM_ANDROID) FPlatformMisc::RequestExit(false);
}

void ATideLabMode::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (!Sea || bFinished) return;
    if (bShots)
    {
        PhaseTime+=DeltaSeconds;
        MoveCamera();
        Probe();
    }
    else if (bTest && Stats->Record(DeltaSeconds,Sea->LastUpdateUs,Sea->GetSimulation()))
    {
        if (++Stage<5) BeginStage();
        else Finish();
    }
}
