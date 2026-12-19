#pragma once

#include "CoreMinimal.h"
#include "TideLiteOcean.h"
#include "TideLiteShowcase.generated.h"

/** A self-contained, scripted example. Place instead of the production ocean. */
UCLASS(Blueprintable)
class TIDELITE_API ATideLiteShowcase : public ATideLiteOcean
{
    GENERATED_BODY()

public:
    ATideLiteShowcase();

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="TideLite|Demo")
    TObjectPtr<UMaterialInterface> PropMaterial;

    // Bit order matches ETideLiteBody. A single bit isolates that object's wake.
    uint8 FeedbackMask = 15;
    bool bHideInactiveProps = false;
    FVector PropPosition(int32 Index) const;

protected:
    virtual void BeginPlay() override;
    virtual void PrepareInputs(float Dt) override;

private:
    UPROPERTY()
    TArray<TObjectPtr<UProceduralMeshComponent>> Props;

    UPROPERTY()
    TArray<TObjectPtr<UTideLiteSourceComponent>> Markers;

    double PlayTime = -0.9;
};
