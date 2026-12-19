#include "TideLiteShowcase.h"
#include "TideLiteSourceComponent.h"
#include "Materials/MaterialInterface.h"
#include "TideDemoData.inl"

namespace
{
void CreateTideProp(UProceduralMeshComponent& Mesh, const tide_demo::Model& Data)
{
    TArray<FVector> Positions, Normals;
    TArray<int32> Triangles;
    TArray<FColor> Colors;
    const TArray<FVector2D> EmptyUV;
    const TArray<FProcMeshTangent> EmptyTangents;
    Positions.Reserve(3*Data.count);
    Normals.Reserve(3*Data.count);
    Triangles.Reserve(3*Data.count);
    Colors.Reserve(3*Data.count);

    auto Point = [&Data](int32 I)
    {
        const tide_demo::Point& P = Data.points[I];
        // Mirror the demo's left-positive Y into UE. This also reverses face winding.
        return FVector(.1*P.x, -.1*P.y, .1*P.z);
    };
    const FVector Light = FVector(-.45,.38,1).GetSafeNormal();
    for (int32 I=0; I<Data.count; ++I)
    {
        const tide_demo::Face& F = Data.faces[I];
        const FVector A = Point(F.a), B = Point(F.b), C = Point(F.c);
        const FVector N = FVector::CrossProduct(C-A,B-A).GetSafeNormal();
        const float Intensity = .49f+.15f*float(N.Z)+.42f*FMath::Max(0.f,float(N | Light));
        FLinearColor Albedo = FLinearColor::FromSRGBColor(FColor(F.r,F.g,F.b8,255))*Intensity;
        Albedo.A = 1;
        const FColor Color = Albedo.ToFColor(false);
        Positions.Add(A); Positions.Add(B); Positions.Add(C);
        for (int32 J=0; J<3; ++J)
        {
            Triangles.Add(3*I+J);
            Normals.Add(N);
            Colors.Add(Color);
        }
    }
    Mesh.CreateMeshSection(0, Positions, Triangles, Normals, EmptyUV, Colors, EmptyTangents, false);
}
}

ATideLiteShowcase::ATideLiteShowcase()
{
    Tier = ETideLiteTier::Balanced;
    HeightScale = .75f;
    const float Gains[4] = {1.18f,1.42f,1.35f,1.13f};
    for (int32 I=0; I<4; ++I)
    {
        auto* Mesh = CreateDefaultSubobject<UProceduralMeshComponent>(*FString::Printf(TEXT("DemoProp%d"),I));
        Mesh->SetupAttachment(Surface);
        Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Mesh->SetGenerateOverlapEvents(false);
        Mesh->SetCanEverAffectNavigation(false);
        Mesh->SetCastShadow(false);
        Props.Add(Mesh);

        auto* Marker = CreateDefaultSubobject<UTideLiteSourceComponent>(*FString::Printf(TEXT("DemoSource%d"),I));
        Marker->Body = static_cast<ETideLiteBody>(I);
        Marker->Strength = Gains[I];
        Marker->Ocean = this;
        Marker->SetupAttachment(Mesh);
        Markers.Add(Marker);
    }
}

void ATideLiteShowcase::BeginPlay()
{
    Super::BeginPlay();
    if (GetNetMode() == NM_DedicatedServer) return;
    for (int32 I=0; I<4; ++I)
    {
        const bool bEnabled = (FeedbackMask & (1 << I)) != 0;
        Markers[I]->BindOcean(bEnabled ? this : nullptr);
        if (bHideInactiveProps && !bEnabled) continue;
        CreateTideProp(*Props[I], tide_demo::Models[I]);
        if (PropMaterial) Props[I]->SetMaterial(0,PropMaterial);
    }
}

FVector ATideLiteShowcase::PropPosition(int32 Index) const
{
    return Props.IsValidIndex(Index) ? Props[Index]->GetComponentLocation() : GetActorLocation();
}

void ATideLiteShowcase::PrepareInputs(float Dt)
{
    PlayTime += Dt;
    const float T = float(PlayTime);
    auto Place = [this](int32 I, float X, float Y, float Z, float DX, float DY, float Pitch, float Roll)
    {
        FVector P = GetActorLocation()+FVector(X*100,-Y*100,0);
        P.Z = AmbientHeight(P)+Z*100;
        const float Heading = FMath::Atan2(-DY,DX);
        const FRotator R(FMath::RadiansToDegrees(Pitch),FMath::RadiansToDegrees(Heading),
                         FMath::RadiansToDegrees(Roll));
        Props[I]->SetWorldLocationAndRotation(P,R);
    };
    const float K = T*1.04f, A = tide::Tau*T/4.75f, J = T*.425f;
    Place(0,-3.1f+3.86f*FMath::Sin(K),1.28f+2.56f*FMath::Cos(K),.01f,
          3.86f*FMath::Cos(K),-2.56f*FMath::Sin(K),.035f,-.08f);
    const float Leap = FMath::Cos(A);
    Place(1,4.15f+3.18f*FMath::Sin(A),1.38f+.52f*FMath::Sin(A),
          FMath::Max(-1.02f,1.45f-2.74f*(1-Leap)),3.18f*Leap,.52f*Leap,
          FMath::Atan2(-2.74f*FMath::Sin(A),FMath::Max(.35f,3.18f*FMath::Abs(Leap))),0);
    Place(2,-4.38f+.25f*FMath::Sin(1.25f*T),-3.06f+.28f*FMath::Cos(T),
          .12f*FMath::Sin(3.4f*T)-.09f*FMath::Sin(2.1f*T),1,.35f+.24f*FMath::Sin(T),
          .08f*FMath::Cos(T*2.7f),.105f*FMath::Sin(3*T));
    Place(3,2.94f+3.13f*FMath::Sin(J),-3.38f+.94f*FMath::Cos(J),.02f,
          3.13f*FMath::Cos(J),-.94f*FMath::Sin(J),0,.14f*FMath::Sin(tide::Tau*T));
}
