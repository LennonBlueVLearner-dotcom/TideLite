#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ProceduralMeshComponent.h"
#include "TideKernel.h"
#include "TideLiteOcean.generated.h"

class UTideLiteSourceComponent;
class UMaterialInterface;

UENUM(BlueprintType)
enum class ETideLiteTier : uint8
{
    Economy, Balanced, Detail
};

USTRUCT(BlueprintType)
struct TIDELITE_API FTideLiteWave
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Wave", meta=(ClampMin="0", Units="cm"))
    float AmplitudeCm = 16;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Wave", meta=(ClampMin="1", Units="cm"))
    float WavelengthCm = 1200;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Wave")
    float DirectionDegrees = 17;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Wave")
    float SpeedScale = 1;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Wave")
    float PhaseDegrees = 0;
};

UCLASS(Blueprintable)
class TIDELITE_API ATideLiteOcean : public AActor
{
    GENERATED_BODY()

public:
    ATideLiteOcean();
    virtual void Tick(float DeltaSeconds) override;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="TideLite")
    TObjectPtr<UProceduralMeshComponent> Surface;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="TideLite")
    TObjectPtr<UMaterialInterface> WaterMaterial;

    /** Set before BeginPlay. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="TideLite")
    ETideLiteTier Tier = ETideLiteTier::Economy;

    /** Optional. The high resolution square follows this actor in whole cells. */
    UPROPERTY(EditInstanceOnly, BlueprintReadWrite, Category="TideLite")
    TObjectPtr<AActor> FollowTarget;

    /** First eight layers are used. An empty array gives flat ambient water. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TideLite|Waves")
    TArray<FTideLiteWave> Waves;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TideLite|Waves", meta=(ClampMin="0", ClampMax="8"))
    float HeightScale = 1;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TideLite|Waves", meta=(ClampMin="0.1", ClampMax="10"))
    float WavelengthScale = 1;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TideLite|Waves")
    float DirectionOffset = 0;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TideLite|Waves", meta=(ClampMin="0", ClampMax="4"))
    float TimeScale = 1;

    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="TideLite|Stats")
    int32 ActiveEvents = 0;

    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="TideLite|Stats")
    int32 LocalVisits = 0;

    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="TideLite|Stats")
    int32 SkippedEvents = 0;

    /** Returns false outside the detailed area and falls back to analytic swell. */
    UFUNCTION(BlueprintPure, Category="TideLite")
    bool SampleSurface(FVector WorldPoint, float& HeightWorldCm) const;

    /** The analytic waterline without interaction waves, useful as a float target. */
    UFUNCTION(BlueprintPure, Category="TideLite")
    float AmbientHeight(FVector WorldPoint) const;

    /** Animation notify. Pass the actual hand contact position in world cm. */
    UFUNCTION(BlueprintCallable, Category="TideLite")
    bool StrokeAt(FVector WorldPoint, float Strength = 1.0f);

    void AddSource(UTideLiteSourceComponent* Source);
    void RemoveSource(UTideLiteSourceComponent* Source);

    // Optional instrumentation for the separate TideLab project. Set before BeginPlay.
    bool bMeasureUpdate = false;
    bool bPropsOnly = false;
    double LastUpdateUs = -1;
    const tide::Ocean& GetSimulation() const { return Sim; }

protected:
    virtual void BeginPlay() override;
    /** Hook for the example scene. Called after advancing ambient waves and before sampling markers. */
    virtual void PrepareInputs(float) {}

private:
    tide::Ocean Sim;
    TArray<tide::Vertex> Field;
    TArray<TWeakObjectPtr<UTideLiteSourceComponent>> Sources;
    TArray<FVector> Positions, Normals;
    TArray<FVector2D> UVs;
    TArray<FColor> Colors;
    TArray<FProcMeshTangent> Tangents;
    float Elapsed = 0;
    float UntilUpdate = 0;
    void UpdateSea(float Dt, bool First);
};
