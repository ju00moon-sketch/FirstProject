#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "MMOCharacter.generated.h"

class UCameraComponent;
class USpringArmComponent;
class UInputAction;
class UInputMappingContext;
struct FInputActionValue;

/**
 * 플레이어 캐릭터의 기본 클래스.
 *
 * 이동/회전 자체의 네트워크 동기화는 ACharacter가 들고 있는
 * UCharacterMovementComponent가 처리한다. 이 컴포넌트는 클라이언트에서
 * 먼저 움직여 보여주고(client prediction), 서버가 검증한 결과와 어긋나면
 * 되돌리는(server reconciliation) 로직을 내장하고 있어서 MMO처럼
 * 지연시간이 있는 환경에서도 조작감을 유지할 수 있다.
 *
 * 반대로 "달리기 중인가?" 같은 우리가 새로 만든 상태는 자동으로 동기화되지
 * 않으므로, 직접 서버 RPC + 리플리케이션으로 맞춰줘야 한다.
 */
UCLASS()
class FIRSTPROJECT_API AMMOCharacter : public ACharacter
{
	GENERATED_BODY()

public:
	AMMOCharacter();

	virtual void SetupPlayerInputComponent(UInputComponent* PlayerInputComponent) override;
	virtual void NotifyControllerChanged() override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** 다른 시스템(애니메이션 BP 등)에서 달리기 상태를 읽을 때 사용한다. */
	UFUNCTION(BlueprintPure, Category = "Movement")
	bool IsSprinting() const { return bIsSprinting; }

protected:
	// ~ 카메라 ~

	/** 캐릭터 뒤쪽으로 카메라를 밀어내는 팔. 벽에 닿으면 자동으로 당겨진다. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Camera")
	TObjectPtr<USpringArmComponent> CameraBoom;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Camera")
	TObjectPtr<UCameraComponent> FollowCamera;

	// ~ 입력 (에디터에서 에셋을 지정해야 동작한다) ~

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Input")
	TObjectPtr<UInputMappingContext> DefaultMappingContext;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Input")
	TObjectPtr<UInputAction> MoveAction;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Input")
	TObjectPtr<UInputAction> LookAction;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Input")
	TObjectPtr<UInputAction> JumpAction;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Input")
	TObjectPtr<UInputAction> SprintAction;

	// ~ 이동 속도 설정 ~

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Movement", meta = (ClampMin = "0.0"))
	float WalkSpeed = 400.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Movement", meta = (ClampMin = "0.0"))
	float SprintSpeed = 700.f;

	// ~ 입력 처리 ~

	void Move(const FInputActionValue& Value);
	void Look(const FInputActionValue& Value);
	void StartSprint();
	void StopSprint();

private:
	/**
	 * 달리기 상태. COND_SkipOwner 조건으로 복제되므로 서버는 이 값을
	 * "조작 중인 본인을 제외한" 다른 클라이언트들에게만 내려보낸다.
	 * 본인은 이미 로컬에서 즉시 반영했기 때문에 되돌려받을 필요가 없다.
	 */
	UPROPERTY(ReplicatedUsing = OnRep_IsSprinting)
	bool bIsSprinting = false;

	UFUNCTION()
	void OnRep_IsSprinting();

	/** 클라이언트가 서버에게 달리기 상태 변경을 요청한다. */
	UFUNCTION(Server, Reliable)
	void ServerSetSprinting(bool bNewSprinting);

	void SetSprinting(bool bNewSprinting);
	void ApplyMaxWalkSpeed();
};
