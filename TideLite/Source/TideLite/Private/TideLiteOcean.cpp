#include "TideLiteOcean.h"
#include "TideLiteSourceComponent.h"
#include "Materials/MaterialInterface.h"
#include "HAL/PlatformTime.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

namespace
{
uint8 TideByte(float Value)
{
    return static_cast<uint8>(255.f * tide::sat(Value) + .5f);
}
}

ATideLiteOcean::ATideLiteOcean()
{
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.TickGroup = TG_PostPhysics;
    Surface = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("TideSurface"));
    SetRootComponent(Surface);
    Surface->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Surface->SetGenerateOverlapEvents(false);
    Surface->SetCanEverAffectNavigation(false);
    Surface->SetCastShadow(false);
    const tide::Spectrum Preset;
    for (int32 Index = 0; Index < Preset.count; ++Index)
    {
        const tide::Band& Band = Preset.layers[Index];
        FTideLiteWave& Wave = Waves.AddDefaulted_GetRef();
        Wave.AmplitudeCm = Band.amplitude * 100;
        Wave.WavelengthCm = Band.length * 100;
        Wave.DirectionDegrees = Band.degrees;
        Wave.SpeedScale = Band.speed;
        Wave.PhaseDegrees = FMath::RadiansToDegrees(Band.phase);
    }
}

void ATideLiteOcean::BeginPlay()
{
    Super::BeginPlay();
    if (GetNetMode() == NM_DedicatedServer)
    {
        SetActorTickEnabled(false);
        return;
    }
    // Mesh and query coordinates use world-aligned centimetres relative to a stationary origin.
    SetActorRotation(FRotator::ZeroRotator);
    SetActorScale3D(FVector::OneVector);
    Sim.init(tide::quality(static_cast<int>(Tier)));
    const int32 Count = Sim.side * Sim.side;
    Field.SetNumUninitialized(Count);
    Positions.SetNumUninitialized(Count);
    Normals.SetNumUninitialized(Count);
    Colors.SetNumUninitialized(Count);
    UVs.SetNumUninitialized(Count);
    Tangents.SetNum(Count);
    if (WaterMaterial) Surface->SetMaterial(0, WaterMaterial);
    UntilUpdate = 1.f / Sim.config.hz;
    UpdateSea(0, true);
}

void ATideLiteOcean::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    LastUpdateUs = -1;
    if (!Sim.side || DeltaSeconds <= 0) return;
    Elapsed += DeltaSeconds;
    UntilUpdate -= DeltaSeconds;
    if (UntilUpdate > KINDA_SMALL_NUMBER) return;
    // Keep fractional scheduling error, never run a backlog of mesh uploads.
    const float Interval = 1.f / Sim.config.hz;
    UntilUpdate += Interval;
    if (UntilUpdate <= 0) UntilUpdate = Interval;
    const double Started = bMeasureUpdate ? FPlatformTime::Seconds() : 0;
    UpdateSea(Elapsed, false);
    if (bMeasureUpdate && !bPropsOnly) LastUpdateUs = (FPlatformTime::Seconds()-Started)*1.e6;
    Elapsed = 0;
}

void ATideLiteOcean::AddSource(UTideLiteSourceComponent* Source)
{
    Sources.AddUnique(TWeakObjectPtr<UTideLiteSourceComponent>(Source));
}
void ATideLiteOcean::RemoveSource(UTideLiteSourceComponent* Source)
{
    Sources.RemoveSwap(TWeakObjectPtr<UTideLiteSourceComponent>(Source));
}

void ATideLiteOcean::UpdateSea(float Dt, bool First)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(TideLite_Update);
    const FVector Origin = GetActorLocation();
    const FVector View = IsValid(FollowTarget) ? FollowTarget->GetActorLocation()-Origin : FVector::ZeroVector;
    Sim.follow(float(View.X*.01), float(View.Y*.01));
    tide::Spectrum Sea;
    Sea.count = FMath::Min(Waves.Num(), tide::MaxBands);
    Sea.scale = FMath::Clamp(HeightScale, 0.f, 8.f);
    Sea.stretch = FMath::Clamp(WavelengthScale, .1f, 10.f);
    Sea.turn = DirectionOffset;
    Sea.rate = FMath::Clamp(TimeScale, 0.f, 4.f);
    for (int32 I = 0; I < Sea.count; ++I)
    {
        const FTideLiteWave& W = Waves[I];
        Sea.layers[I] = {W.AmplitudeCm*.01f, W.WavelengthCm*.01f, W.DirectionDegrees,
                         W.SpeedScale, FMath::DegreesToRadians(W.PhaseDegrees)};
    }
    Sim.advance(Sea, Dt);
    PrepareInputs(Dt);
    if (bPropsOnly) return;
    for (int32 I = Sources.Num()-1; I >= 0; --I)
    {
        UTideLiteSourceComponent* Source = Sources[I].Get();
        if (!Source) { Sources.RemoveAtSwap(I); continue; }
        if (!Source->IsActive()) { Source->ResetHistory(); continue; }
        const FVector P = (Source->GetComponentLocation()-Origin)*.01;
        Source->Track.observe(Sim, static_cast<tide::Kind>(Source->Body), float(P.X), float(P.Y),
            float(P.Z), Dt, Source->Strength, Source->SizeScale, Source->bAutomaticStrokes);
    }
    {
        TRACE_CPUPROFILER_EVENT_SCOPE(TideLite_Compose);
        Sim.compose(Field.GetData());
    }
    ActiveEvents = Sim.used;
    LocalVisits = Sim.stats.visits;
    SkippedEvents = Sim.stats.skipped;

    TRACE_CPUPROFILER_EVENT_SCOPE(TideLite_Mesh);
    const int32 N = Sim.side;
    for (int32 Y = 0; Y < N; ++Y)
    {
        for (int32 X = 0; X < N; ++X)
        {
            const int32 I = Y*N+X;
            const tide::Vertex& V = Field[I];
            const float PX = Sim.centerX + Sim.axis[X], PY = Sim.centerY + Sim.axis[Y];
            Positions[I] = FVector(PX*100, PY*100, V.z*100);
            Normals[I] = FVector(V.nx,V.ny,V.nz);
            // Orthogonal to the normal even on steep crests.
            Tangents[I] = FProcMeshTangent(FVector(V.nz,0,-V.nx).GetSafeNormal(), false);
            UVs[I] = FVector2D(PX*.1f,PY*.1f);
            Colors[I] = FColor(TideByte(.5f+.5f*V.nx), TideByte(.5f+.5f*V.ny),
                               TideByte(V.foam), TideByte(.5f+.88f*V.z));
        }
    }
    if (First)
    {
        TArray<int32> Indices;
        Indices.Reserve((N-1)*(N-1)*6);
        for (int32 Y = 0; Y < N-1; ++Y)
        {
            for (int32 X = 0; X < N-1; ++X)
            {
                const int32 I = Y*N+X;
                Indices.Add(I); Indices.Add(I+N); Indices.Add(I+1);
                Indices.Add(I+1); Indices.Add(I+N); Indices.Add(I+N+1);
            }
        }
        Surface->CreateMeshSection(0, Positions, Indices, Normals, UVs, Colors, Tangents, false);
    }
    else Surface->UpdateMeshSection(0, Positions, Normals, UVs, Colors, Tangents);
}

bool ATideLiteOcean::SampleSurface(FVector WorldPoint, float& HeightWorldCm) const
{
    const FVector P = (WorldPoint-GetActorLocation())*.01;
    float Height = 0;
    const bool bInside = !bPropsOnly && Sim.sample(Field.GetData(),float(P.X),float(P.Y),Height);
    HeightWorldCm = bInside ? float(GetActorLocation().Z + Height*100) : AmbientHeight(WorldPoint);
    return bInside;
}

float ATideLiteOcean::AmbientHeight(FVector WorldPoint) const
{
    const FVector P = (WorldPoint-GetActorLocation())*.01;
    return float(GetActorLocation().Z + 100*Sim.ambient(float(P.X),float(P.Y)));
}

bool ATideLiteOcean::StrokeAt(FVector WorldPoint, float Strength)
{
    if (!Sim.side || WorldPoint.ContainsNaN()) return false;
    const FVector P = (WorldPoint-GetActorLocation())*.01;
    if (FMath::Abs(float(P.Z)-Sim.ambient(float(P.X),float(P.Y))) > .65f) return false;
    return Sim.emit({tide::Swimmer, float(P.X), float(P.Y), 1,0,
        .085f*tide::limit(Strength,0,3), 0,1.22f,1.3f,.1f});
}
