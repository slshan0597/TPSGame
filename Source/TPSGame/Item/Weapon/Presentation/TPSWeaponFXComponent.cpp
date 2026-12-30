// Fill out your copyright notice in the Description page of Project Settings.


#include "Item/Weapon/Presentation/TPSWeaponFXComponent.h"
#include "Item/Weapon/TPSWeapon.h"
#include "Item/Weapon/Presentation/TPSWeaponAnimInstance.h"
#include "Audio/TPSAudioLibrary.h"
#include "Camera/CameraShakeBase.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "TimerManager.h"

UTPSWeaponFXComponent::UTPSWeaponFXComponent()
{
	// 매 프레임 할 일이 없음 (사격 컴포넌트가 한 발마다 호출)
	PrimaryComponentTick.bCanEverTick = false;
}


//======================================================================
// 사격 (발마다: 사격음, 총구 화염, 노리쇠, 탄피, 카메라 흔들림)
//======================================================================

/**
 * 사격 연출 한 발
 *	- 전용 서버는 화면이 없으므로 생략 (리슨 서버 호스트는 화면이 있어 실행)
 *	- 사격음: 공용 재생 함수 (쏜 사람의 화면은 2D, 다른 화면은 총구 위치에서 3D)
 *	- 노리쇠: 무기 메시의 무기 애님 인스턴스에 발사 알림 (후퇴 -> 복귀)
 *	- 총구 화염: 총구 소켓에 붙여 생성 (반동·애니메이션으로 총이 움직여도 따라감)
 *	  'KeepRelativeOffset'	: 위치(0)·회전(MuzzleFlashRotation)을 소켓 기준 값으로 사용
 *	  'AutoRelease'			: 재생이 끝나면 풀로 돌려보내 다음 발에 다시 씀 (초당 10번 생성되는 효과의 생성 비용 절약, 수명은 풀이 관리)
 *	- 노리쇠가 끝까지 후퇴한 시점: 노리쇠 소리 + 탄피 (PlayBoltRearward)
 *	  무기 애님 인스턴스의 후퇴 시간 뒤에 타이머로 실행 (발마다 따로 예약 -> 한 프레임에 여러 발이 와도 발마다 탄피 하나)
 *	  무기 애님 블루프린트가 없는 무기는 노리쇠가 움직이지 않으므로 발사 순간에 실행
 */
void UTPSWeaponFXComponent::PlayFireEffects(USkeletalMeshComponent* WeaponMesh, FName MuzzleSocketName, const FVector& ShotOrigin, UStaticMesh* ShellMesh, bool bChambered)
{
	if (GetNetMode() == NM_DedicatedServer) return;

	UTPSAudioLibrary::PlaySound(this, FireSound.Get(), ShotOrigin, GetOwner());	// 소리를 낸 액터 = 무기 (주인 캐릭터로 내 소리인지 판단)

	// 노리쇠 왕복 (무기 메시에 무기 애님 블루프린트가 있을 때만)
	UTPSWeaponAnimInstance* WeaponAnim = WeaponMesh ? Cast<UTPSWeaponAnimInstance>(WeaponMesh->GetAnimInstance()) : nullptr;

	if (WeaponAnim) WeaponAnim->NotifyFired(bChambered);

	if (MuzzleFlashSystem && WeaponMesh && WeaponMesh->DoesSocketExist(MuzzleSocketName))
	{
		UNiagaraFunctionLibrary::SpawnSystemAttached(
			MuzzleFlashSystem,
			WeaponMesh,
			MuzzleSocketName,
			FVector::ZeroVector,
			MuzzleFlashRotation,
			EAttachLocation::KeepRelativeOffset,
			false,
			true,
			ENCPoolMethod::AutoRelease);
	}

	// 다시 쏘면 사격 종료 연기는 새로 만들기만 멈춤 (이미 나온 연기는 자연스럽게 사라지고 컴포넌트도 저절로 삭제)
	if (BarrelSmoke.IsValid()) BarrelSmoke->Deactivate();

	if (!WeaponMesh) return;

	const float BoltRearwardTime = WeaponAnim ? WeaponAnim->GetBoltRearwardTime() : 0.f;

	if (BoltRearwardTime <= 0.f)
	{
		PlayBoltRearward(WeaponMesh, ShellMesh);

		return;
	}

	// 예약 시간 동안 무기가 사라질 수 있어 약한 참조로 넘김 (사라졌으면 생략)
	TWeakObjectPtr<const UTPSWeaponFXComponent> WeakThis(this);
	TWeakObjectPtr<USkeletalMeshComponent>		WeakMesh(WeaponMesh);
	TWeakObjectPtr<UStaticMesh>					WeakShellMesh(ShellMesh);

	FTimerHandle TimerHandle;	// 발마다 새 예약 (취소할 일이 없어 저장하지 않음)

	GetWorld()->GetTimerManager().SetTimer(TimerHandle, FTimerDelegate::CreateLambda([WeakThis, WeakMesh, WeakShellMesh]()
		{
			if (WeakThis.IsValid() && WeakMesh.IsValid()) WeakThis->PlayBoltRearward(WeakMesh.Get(), WeakShellMesh.Get());
		}), BoltRearwardTime, false);
}

/**
 * 노리쇠가 끝까지 후퇴한 시점 (탄피가 약실에서 빠져 배출구로 튀어나가는 순간)
 *	- 노리쇠 소리: 내 화면 전용 (다른 화면에서는 사격음에 묻히는 작은 소리라 발마다 소리 수를 늘리지 않음)
 *	- 탄피	: 모든 화면, Eject 소켓 위치에 생성 (붙이지 않음, 사수 속도 전달, 탄약의 탄피 메시를 User 파라미터 'ShellMesh'로 전달)
 */
void UTPSWeaponFXComponent::PlayBoltRearward(USkeletalMeshComponent* WeaponMesh, UStaticMesh* ShellMesh) const
{
	UTPSAudioLibrary::PlaySound(this, BoltSound.Get(), WeaponMesh->GetComponentLocation(), GetOwner(), false);

	if (ShellEjectSystem) SpawnShellEject(WeaponMesh, ShellMesh);
}

void UTPSWeaponFXComponent::SpawnShellEject(USkeletalMeshComponent* WeaponMesh, UStaticMesh* ShellMesh) const
{
	if (!WeaponMesh->DoesSocketExist(ShellEjectSocketName)) return;

	const FTransform SocketTransform = WeaponMesh->GetSocketTransform(ShellEjectSocketName);

	UNiagaraComponent* ShellComponent = UNiagaraFunctionLibrary::SpawnSystemAtLocation(
		this,
		ShellEjectSystem,
		SocketTransform.GetLocation(),
		SocketTransform.Rotator(),
		FVector::OneVector,
		false,
		false,
		ENCPoolMethod::AutoRelease);

	if (!ShellComponent) return;

	const AActor* Weapon  = GetOwner();
	const AActor* Shooter = Weapon ? Weapon->GetOwner() : nullptr;

	ShellComponent->SetVariableVec3(TEXT("InheritVelocity"), Shooter ? Shooter->GetVelocity() : FVector::ZeroVector);

	// 탄피 모양 (탄약의 탄피 메시, Mesh Renderer의 Mesh Parameter Binding에 연결된 User 파라미터)
	//	- 풀에서 재사용되는 컴포넌트라 매번 지정 (없으면 나이아가라 User 파라미터의 기본 메시)
	if (ShellMesh) ShellComponent->SetVariableObject(TEXT("ShellMesh"), ShellMesh);

	ShellComponent->Activate(true);
}

/**
 * 사격 카메라 흔들림 (쏜 사람 화면만)
 *	- 카메라 매니저가 최종 화면에만 더함 -> 조준 계산(카메라 컴포넌트 + 컨트롤러 회전)·서버 검증·크로스헤어와 무관
 *	- 배율: 비조준 / 조준
 */
void UTPSWeaponFXComponent::PlayFireCameraShake(APlayerController* ShooterController, bool bADS) const
{
	if (!FireCameraShake || !ShooterController || !ShooterController->PlayerCameraManager) return;

	ShooterController->PlayerCameraManager->StartCameraShake(FireCameraShake, bADS ? FireCameraShakeScaleADS : FireCameraShakeScaleHip);
}


//======================================================================
// 사격 종료 후 총구 연기
//======================================================================

/**
 * 사격 종료 후 총구 연기 (이어진 사격이 끝나는 순간, 모든 화면)
 *	- 전용 서버는 화면이 없으므로 생략
 *	- 'SetAbsolute'	: 위치는 총구를 따라가고 회전만 월드 기준 (총을 기울여도 연기는 위로 오름)
 */
void UTPSWeaponFXComponent::PlayBarrelSmoke()
{
	const ATPSWeapon* Weapon = GetWeapon();

	if (GetNetMode() == NM_DedicatedServer || !BarrelSmokeSystem || !Weapon)					  return;
	if (!Weapon->GetMesh() || !Weapon->GetMesh()->DoesSocketExist(Weapon->GetMuzzleSocketName())) return;

	BarrelSmoke = UNiagaraFunctionLibrary::SpawnSystemAttached(BarrelSmokeSystem, Weapon->GetMesh(), Weapon->GetMuzzleSocketName(), FVector::ZeroVector, FRotator::ZeroRotator, EAttachLocation::KeepRelativeOffset, true);

	if (BarrelSmoke.IsValid()) BarrelSmoke->SetAbsolute(false, true, false);
}


//======================================================================
// 그 밖의 소리 (빈 격발, 조정간, 흔들림, 재장전)
//======================================================================

/**
 * 빈 격발 (쏜 사람 화면만)
 *	- 복제하지 않는 작은 동작이라 내 화면 전용 (다른 화면에서는 재생하지 않음)
 *	- 무기 방아쇠만 당김 (노리쇠는 움직이지 않음), 빈 격발 소리
 */
void UTPSWeaponFXComponent::PlayDryFire(USkeletalMeshComponent* WeaponMesh, const FVector& Location) const
{
	if (UTPSWeaponAnimInstance* WeaponAnim = WeaponMesh ? Cast<UTPSWeaponAnimInstance>(WeaponMesh->GetAnimInstance()) : nullptr) WeaponAnim->NotifyDryFire();

	UTPSAudioLibrary::PlaySound(this, DryFireSound.Get(), Location, GetOwner(), false);
}

/**
 * 조정간 소리 (모든 화면에서 호출되지만 쏜 사람 화면에서만 재생)
 *	- 작은 소리라 다른 사람에게는 들리지 않게 (공용 재생 함수의 내 화면 전용)
 */
void UTPSWeaponFXComponent::PlayFireModeSwitch(const FVector& Location) const
{
	UTPSAudioLibrary::PlaySound(this, FireModeSound.Get(), Location, GetOwner(), false);
}

/**
 * 무기 흔들림 소리
 *	- 캐릭터가 몸이 크게 움직일 때(점프·착지·달리기 자세 시작·끝)·매 걸음 (같은 큐)
 *	- 작은 소리라 내 화면 전용 (공용 재생 함수의 내 화면 전용)
 *	- 겹침: 사운드 큐의 Concurrency (무기별 하나, 새 소리가 오래된 소리를 짧게 줄이며 교체)
 */
void UTPSWeaponFXComponent::PlaySway(const FVector& Location, float VolumeMultiplier) const
{
	UTPSAudioLibrary::PlaySound(this, SwaySound.Get(), Location, GetOwner(), false, -1.f, VolumeMultiplier);
}

/**
 * 재장전 소리 (모든 화면)
 *	- 상대의 재장전을 소리로 알 수 있게 다른 사람 화면에서도 무기 위치에서 3D (들리는 거리는 소리 에셋의 Attenuation으로 근거리)
 */
void UTPSWeaponFXComponent::PlayReloadSound(ETPSReloadEvent Event) const
{
	const TObjectPtr<USoundBase>* Sound  = ReloadSounds.Find(Event);
	const AActor*				  Weapon = GetOwner();

	if (!Sound || !*Sound || !Weapon) return;

	UTPSAudioLibrary::PlaySound(this, Sound->Get(), Weapon->GetActorLocation(), Weapon);
}
