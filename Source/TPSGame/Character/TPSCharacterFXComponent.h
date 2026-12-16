// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "TPSCharacterFXComponent.generated.h"

class USoundBase;
class USkeletalMeshComponent;

/**
 * 캐릭터 연출 (캐릭터가 기본 컴포넌트로 가짐, 화면용이라 복제하지 않음)
 *	- 효과음(SFX): 점프·착지·옷·장비 소리, 이후 발소리·캐릭터 파티클 (보이스는 캐릭터 보이스 컴포넌트)
 *	- 캐릭터가 상태가 바뀔 때 호출 (점프·착지 등), 어느 화면에서 불려도 됨 -> 누구에게 들릴지는 공용 재생 함수가 거름
 *	- 걸음		: 발 뼈 높이로 발이 땅에 닿는 순간을 직접 감지 (애니메이션마다 노티파이를 두지 않음, 걷기·달리기·제자리 회전 공용)
 *	- 소리 규칙	: 효과음은 내 화면 전용 2D (남에게는 발소리만 3D, 발소리는 이후 단계), 볼륨 묶음 SCL_SFX
 *	- 설정		: 캐릭터 BP의 컴포넌트 패널에서 이 컴포넌트(FXComponent)를 선택해 지정
 */
UCLASS(ClassGroup = (TPS), meta = (BlueprintSpawnableComponent))
class TPSGAME_API UTPSCharacterFXComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UTPSCharacterFXComponent();

	// 걸음 감지 (매 프레임, 애니메이션이 끝난 뒤)
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	// 점프 시작 (캐릭터의 OnJumped가 호출)
	void PlayJump() const;

	// 착지 (캐릭터의 Landed가 호출, bHard: 강한 착지인지 = 캐릭터가 떨어진 속도로 판단)
	void PlayLand(bool bHard) const;

	// 옷·장비 소리 (몸이 크게 움직일 때, 캐릭터의 PlayMotionFX가 호출, 무기 흔들림 소리와 같은 순간)
	void PlayMovement() const;

protected:
	// 걸음 감지 준비 (발 높이를 읽을 메시, 기본 자세의 발 높이)
	virtual void BeginPlay() override;

	UPROPERTY(EditDefaultsOnly, Category = "FX|Jump")
	TObjectPtr<USoundBase> JumpSound;

	// 착지 효과음 (일반 / 강한, 어느 쪽인지는 캐릭터가 떨어진 속도로 판단)
	UPROPERTY(EditDefaultsOnly, Category = "FX|Land")
	TObjectPtr<USoundBase> LandSound;

	UPROPERTY(EditDefaultsOnly, Category = "FX|Land")
	TObjectPtr<USoundBase> LandHardSound;

	// 옷·장비 소리 (몸이 크게 움직일 때 + 매 걸음, 사운드 큐: 여러 소리 중 무작위, 겹침은 큐의 Concurrency: 캐릭터별 하나)
	UPROPERTY(EditDefaultsOnly, Category = "FX|Movement")
	TObjectPtr<USoundBase> MovementSound;

	// 걸음 (발이 땅에 닿는 순간 = 발 뼈가 들렸다가 내려옴, 땅 위에 있을 때만)
	//	- 소리: 매 걸음 옷·장비(MovementSound) + 들고 있는 무기의 흔들림 (큰 움직임과 같은 큐)
	//	- LeftFootBone / RightFootBone	: 발 뼈 이름 (애니메이션 원본 메시 = 태그 AnimSource, 없으면 캐릭터 메시)
	//	- FootLiftHeight	: 발이 기본 자세보다 이만큼(cm) 올라가면 "들림"
	//	- FootPlantHeight	: 들린 발이 이만큼(cm) 아래로 내려오면 "닿음" = 걸음 (두 값의 차이 = 발이 떨려도 반복되지 않는 여유)
	//	- bDebugStep		: 내 캐릭터의 발 높이를 화면에 표시 (기준값 조정용, 초록 = 닿음, 노랑 = 들림)
	UPROPERTY(EditDefaultsOnly, Category = "FX|Step") FName LeftFootBone  = TEXT("foot_l");
	UPROPERTY(EditDefaultsOnly, Category = "FX|Step") FName RightFootBone = TEXT("foot_r");

	UPROPERTY(EditDefaultsOnly, Category = "FX|Step", meta = (ClampMin = "0")) float FootLiftHeight  = 6.f;
	UPROPERTY(EditDefaultsOnly, Category = "FX|Step", meta = (ClampMin = "0")) float FootPlantHeight = 3.f;

	UPROPERTY(EditDefaultsOnly, Category = "FX|Step") bool bDebugStep = false;

private:
	// 효과음 재생 (내 화면 전용 2D)
	void PlaySFX(USoundBase* Sound) const;

	// 걸음 한 번 (옷·장비 소리 + 무기 흔들림, 이후 발소리(바닥 재질별, 남에게도 3D)도 여기서)
	void PlayStep() const;

	TWeakObjectPtr<USkeletalMeshComponent> StepMesh;	// 발 높이를 읽는 메시

	float FootRestHeight[2] = { 0.f, 0.f };		// 기본 자세의 발 높이 (왼발·오른발, 메시 기준 cm)
	bool  bFootPlanted[2]	= { true, true };	// 발이 땅에 닿아 있는지 (왼발·오른발)
};
