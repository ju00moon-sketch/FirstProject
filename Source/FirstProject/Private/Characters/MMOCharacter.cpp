#include "Characters/MMOCharacter.h"

#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/SpringArmComponent.h"
#include "InputActionValue.h"
#include "Net/UnrealNetwork.h"

AMMOCharacter::AMMOCharacter()
{
	// 이동은 CharacterMovementComponent가 처리하므로 매 프레임 Tick이 필요 없다.
	PrimaryActorTick.bCanEverTick = false;

	GetCapsuleComponent()->InitCapsuleSize(42.f, 96.f);

	// 마우스 회전은 카메라만 돌리고, 캐릭터 몸은 실제 이동 방향을 바라보게 한다.
	// (MMORPG에서 흔한 3인칭 조작 방식)
	bUseControllerRotationPitch = false;
	bUseControllerRotationYaw = false;
	bUseControllerRotationRoll = false;

	UCharacterMovementComponent* MovementComponent = GetCharacterMovement();
	MovementComponent->bOrientRotationToMovement = true;
	MovementComponent->RotationRate = FRotator(0.f, 640.f, 0.f);
	MovementComponent->MaxWalkSpeed = WalkSpeed;
	MovementComponent->JumpZVelocity = 500.f;
	MovementComponent->AirControl = 0.2f;
	MovementComponent->BrakingDecelerationWalking = 2000.f;

	CameraBoom = CreateDefaultSubobject<USpringArmComponent>(TEXT("CameraBoom"));
	CameraBoom->SetupAttachment(RootComponent);
	CameraBoom->TargetArmLength = 500.f;
	CameraBoom->SocketOffset = FVector(0.f, 0.f, 60.f);
	CameraBoom->bUsePawnControlRotation = true;

	FollowCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("FollowCamera"));
	FollowCamera->SetupAttachment(CameraBoom, USpringArmComponent::SocketName);
	FollowCamera->bUsePawnControlRotation = false;
}

void AMMOCharacter::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME_CONDITION(AMMOCharacter, bIsSprinting, COND_SkipOwner);
}

void AMMOCharacter::NotifyControllerChanged()
{
	Super::NotifyControllerChanged();

	// 입력 매핑은 화면을 보고 있는 로컬 플레이어에게만 등록한다.
	// 서버에 존재하는 다른 플레이어의 캐릭터에는 등록되지 않는다.
	const APlayerController* PlayerController = Cast<APlayerController>(Controller);
	if (PlayerController == nullptr || DefaultMappingContext == nullptr)
	{
		return;
	}

	if (UEnhancedInputLocalPlayerSubsystem* Subsystem =
		ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(PlayerController->GetLocalPlayer()))
	{
		Subsystem->AddMappingContext(DefaultMappingContext, 0);
	}
}

void AMMOCharacter::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
	Super::SetupPlayerInputComponent(PlayerInputComponent);

	UEnhancedInputComponent* EnhancedInput = Cast<UEnhancedInputComponent>(PlayerInputComponent);
	if (EnhancedInput == nullptr)
	{
		UE_LOG(LogTemp, Error,
			TEXT("%s: EnhancedInputComponent를 찾을 수 없습니다. 프로젝트 설정의 Default Input Component Class를 확인하세요."),
			*GetName());
		return;
	}

	if (MoveAction)
	{
		EnhancedInput->BindAction(MoveAction, ETriggerEvent::Triggered, this, &AMMOCharacter::Move);
	}

	if (LookAction)
	{
		EnhancedInput->BindAction(LookAction, ETriggerEvent::Triggered, this, &AMMOCharacter::Look);
	}

	if (JumpAction)
	{
		EnhancedInput->BindAction(JumpAction, ETriggerEvent::Started, this, &ACharacter::Jump);
		EnhancedInput->BindAction(JumpAction, ETriggerEvent::Completed, this, &ACharacter::StopJumping);
	}

	if (SprintAction)
	{
		EnhancedInput->BindAction(SprintAction, ETriggerEvent::Started, this, &AMMOCharacter::StartSprint);
		EnhancedInput->BindAction(SprintAction, ETriggerEvent::Completed, this, &AMMOCharacter::StopSprint);
	}
}

void AMMOCharacter::Move(const FInputActionValue& Value)
{
	const FVector2D MoveAxis = Value.Get<FVector2D>();
	if (Controller == nullptr || MoveAxis.IsNearlyZero())
	{
		return;
	}

	// 카메라가 바라보는 좌우 방향(Yaw)만 기준으로 삼는다. Pitch를 포함하면
	// 카메라를 아래로 내렸을 때 앞으로 가려다 땅으로 파고드는 입력이 된다.
	const FRotator YawRotation(0.f, Controller->GetControlRotation().Yaw, 0.f);
	const FRotationMatrix YawMatrix(YawRotation);

	AddMovementInput(YawMatrix.GetUnitAxis(EAxis::X), MoveAxis.Y);
	AddMovementInput(YawMatrix.GetUnitAxis(EAxis::Y), MoveAxis.X);
}

void AMMOCharacter::Look(const FInputActionValue& Value)
{
	const FVector2D LookAxis = Value.Get<FVector2D>();

	AddControllerYawInput(LookAxis.X);
	AddControllerPitchInput(LookAxis.Y);
}

void AMMOCharacter::StartSprint()
{
	SetSprinting(true);
}

void AMMOCharacter::StopSprint()
{
	SetSprinting(false);
}

void AMMOCharacter::SetSprinting(bool bNewSprinting)
{
	if (bIsSprinting == bNewSprinting)
	{
		return;
	}

	bIsSprinting = bNewSprinting;

	// 서버 응답을 기다리지 않고 즉시 로컬에 반영해야 키 입력이 즉각적으로 느껴진다.
	ApplyMaxWalkSpeed();

	// 서버가 아니라면(= 조작 중인 클라이언트라면) 서버에도 알려서
	// 서버의 이동 검증과 다른 플레이어 화면에 반영되도록 한다.
	if (!HasAuthority())
	{
		ServerSetSprinting(bNewSprinting);
	}
}

void AMMOCharacter::ServerSetSprinting_Implementation(bool bNewSprinting)
{
	// 실제 서비스에서는 여기서 스태미나 등 조건을 검사해 거부할 수 있어야 한다.
	// 클라이언트가 보낸 값을 그대로 믿으면 속도 핵에 그대로 노출된다.
	bIsSprinting = bNewSprinting;
	ApplyMaxWalkSpeed();
}

void AMMOCharacter::OnRep_IsSprinting()
{
	// 다른 플레이어의 화면에서 이 캐릭터의 속도를 맞춰준다.
	ApplyMaxWalkSpeed();
}

void AMMOCharacter::ApplyMaxWalkSpeed()
{
	GetCharacterMovement()->MaxWalkSpeed = bIsSprinting ? SprintSpeed : WalkSpeed;
}
