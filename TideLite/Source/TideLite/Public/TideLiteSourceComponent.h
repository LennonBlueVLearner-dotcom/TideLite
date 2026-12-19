#pragma once

#include "CoreMinimal.h"
#include "Components/SceneComponent.h"
#include "TideKernel.h"
#include "TideLiteSourceComponent.generated.h"

class ATideLiteOcean;

UENUM(BlueprintType)
enum class ETideLiteBody : uint8
{
    Boat, Dolphin, Crate, Swimmer
};

/** Place this marker on the waterline, or at a dolphin's mid-body. */
UCLASS(ClassGroup=(TideLite), meta=(BlueprintSpawnableComponent))
class TIDELITE_API UTideLiteSourceComponent : public USceneComponent
{
    GENERATED_BODY()
public:
    UTideLiteSourceComponent();

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TideLite")
    ETideLiteBody Body = ETideLiteBody::Boat;

    /** If unset, bind to the first TideLite ocean found at BeginPlay. */
    UPROPERTY(EditInstanceOnly, BlueprintReadOnly, Category="TideLite")
    TObjectPtr<ATideLiteOcean> Ocean;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TideLite", meta=(ClampMin="0", ClampMax="3"))
    float Strength = 1;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TideLite", meta=(ClampMin="0.5", ClampMax="2"))
    float SizeScale = 1;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="TideLite")
    bool bAutomaticStrokes = true;

    UFUNCTION(BlueprintCallable, Category="TideLite")
    void BindOcean(ATideLiteOcean* NewOcean);

    UFUNCTION(BlueprintCallable, Category="TideLite")
    void ResetHistory();

protected:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
    friend class ATideLiteOcean;
    tide::Tracker Track;
};
