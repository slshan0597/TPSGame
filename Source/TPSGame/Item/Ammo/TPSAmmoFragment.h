// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Item/Ammo/TPSAmmoTypes.h"
#include "Item/TPSItemFragment.h"
#include "TPSAmmoFragment.generated.h"

class UStaticMesh;
class UNiagaraSystem;
class USoundBase;
class UTPSBulletImpactSet;

/**
 * 탄약 조각 (탄약 아이템에 붙임, ex_ 'DA_Ammo_545x39')
 *	- 탄 자체의 성질: 구경, 피해량, 기준 총구 속도, 공기저항, 탄피·탄 모양
 *	- 총알 효과: 예광탄(주기 포함), 지나가는 소리, 피탄 (탄도 서브시스템이 이 화면에 맞게 골라 사용)
 *	- 무기가 장전한 탄약 아이템에서 이 조각을 찾아 사용
 *	- 실제 총구 속도 = 기준 총구 속도 x 무기 사격 컴포넌트의 총구 속도 배율 MuzzleVelocityScale (총열 길이 차이)
 *	- 효과 에셋(예광탄·피탄 표·소리)은 현재 모든 탄약이 같은 공용 에셋을 가리킴 (탄종별로 달라지면 다른 에셋 지정)
 *	- 기본값 = 5.45x39mm 근사 (기존 무기 값)
 */
UCLASS()
class TPSGAME_API UTPSAmmoFragment : public UTPSItemFragment
{
	GENERATED_BODY()

public:
	// 구경 (인벤토리 수량 조회·재장전의 기준)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Ammo")
	ETPSAmmoType Caliber = ETPSAmmoType::None;

	// 피해량 (한 발, 부위 배율은 추후)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Ammo", meta = (ClampMin = "0"))
	float Damage = 15.f;

	// 기준 총구 속도 (cm/s, 880 m/s, 탄약 제원의 측정 총열 기준)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Ammo", meta = (ClampMin = "1"))
	float MuzzleVelocity = 88000.f;

	// 공기저항 계수 (1/cm, 탄두 모양의 성질, 감속 = 계수 x 속도^2, 거리 x에서 속도 = 총구 속도 x e^(-계수 x 거리), 300m에서 약 74%)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Ammo", meta = (ClampMin = "0"))
	float DragCoefficient = 0.00001f;

	// 탄피 메시 (무기의 탄피 배출 나이아가라에 User 파라미터 'ShellMesh'로 전달, 비면 나이아가라에 지정된 기본 메시)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Ammo")
	TObjectPtr<UStaticMesh> ShellMesh;

	// 탄 메시 (완성탄, 무기의 탄창 컴포넌트가 손 탄창의 맨 위 탄으로 사용, 비면 맨 위 탄을 보이지 않음)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Ammo")
	TObjectPtr<UStaticMesh> RoundMesh;

	// 예광탄 (탄도를 따라가는 빛나는 줄, 탄도 서브시스템이 매 프레임 옮김)
	//	- TracerSystem		: 예광탄 (모든 화면, 예광탄인 발만)
	//	- TracerInterval	: N발마다 예광탄 (발 번호 % N == 0, 첫 발 포함, 0 = 예광탄 없음, 탄창에 예광탄을 섞어 넣는 비율)
	//	- TracerLength		: 빛줄기 길이 (cm, 총구에서 막 나왔을 때는 총구까지만)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Ammo|Tracer")
	TObjectPtr<UNiagaraSystem> TracerSystem;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Ammo|Tracer", meta = (ClampMin = "0"))
	int32 TracerInterval = 3;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Ammo|Tracer", meta = (ClampMin = "10"))
	float TracerLength = 350.f;

	// 지나가는 소리 (모든 발, 쏜 사람이 아닌 화면에서 듣는 위치 근처를 지나가면 가장 가까운 지점에서 한 번 재생, 겹침은 사운드 큐의 Concurrency)
	//	- FlybySound	: 소리 (사운드 큐: 여러 소리 중 무작위, 높낮이·크기 변화, 감쇠)
	//	- FlybyRadius	: 듣는 위치에서 이 거리(cm) 안을 지나가면 재생 (사운드 큐 감쇠 범위와 맞춤)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Ammo|Flyby")
	TObjectPtr<USoundBase> FlybySound;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Ammo|Flyby", meta = (ClampMin = "0"))
	float FlybyRadius = 500.f;

	// 피탄 효과 표 (면 종류별 효과·탄흔·소리, 피탄 서브시스템이 사용)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Ammo|Impact")
	TObjectPtr<UTPSBulletImpactSet> ImpactSet;

	// 이 발이 예광탄인지 (모든 화면에서 같은 발 번호 -> 같은 결과)
	bool IsTracerShot(int32 ShotIndex) const { return TracerInterval > 0 && ShotIndex % TracerInterval == 0; }

	// 비행 시간 (초, 시작 속도 Velocity(cm/s)로 거리 Distance(cm)를 날아가는 데 걸리는 시간, 영점 계산용)
	//	- 공기저항으로 속도가 거리에 따라 v0 x e^(-kx)로 줄어듦 -> t = (e^(kD) - 1) / (k x v0)
	float GetFlightTime(float Velocity, float Distance) const;
};
