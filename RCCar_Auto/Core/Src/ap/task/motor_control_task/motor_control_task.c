/*
 * motor_control_task.c
 *
 *  Created on: 2026. 11. 12.
 *      Author: kccistc
 *
 *  자율주행 제어 (10ms 마다 motor_control_task() 호출)
 *   - 모드: STOP / RUN / TEST
 *   - RUN 주행 상태: STRAIGHT(직진) -> STOPPING(정지 후 측정·판단) -> TURN(90도 회전)
 *                    -> TURN_CHECK(회전 후 확인) -> STRAIGHT ...,  막히면 REVERSE(후진)
 *   - 판단은 각 센서의 "가장 최근 값"만 사용 (지난 거리는 기억하지 않음)
 *   - 수정 이력은 별도 문서 "자율주행 RC카 코드 수정 이력" 참고
 */

#include "motor_control_task.h"
#include "../../../driver/dc_motor/dc_motor.h"
#include "../../../driver/lcd/lcd.h"
#include "../Dist_task/Dist_task.h"
#include "../../message.h"
#include "cmsis_os.h"
#include <stdbool.h>
#include <stddef.h>

/* ================================================================
 *  튜닝 파라미터
 *  속도 값 = 속도 단계(0~999), 실제 듀티 = 약 300 + 단계 x 0.7
 * ================================================================ */

/* --- 배선 보정 --- */
#define MOTOR_LR_SWAP          1    // 좌/우 모터 맞바꿈 (반대로 연결되어 있음)

/* --- 모터 구동 --- */
#define MOTOR_DUTY_MIN         300  // 바퀴가 겨우 굴러가는 듀티 (속도 1 = 이 듀티)
#define MOTOR_KICK_DUTY        700  // 출발 순간 듀티
#define MOTOR_KICK_MS          50   // 출발 순간 듀티 유지 시간

/* --- 직진 --- */
#define SPEED_MAX_DEFAULT      400  // 직진 속도 (UART "SPD<n>*" 로 변경)
#define SPEED_SLOW             250  // 앞이 가까울 때 속도
#define SPEED_LIMIT            600  // 바퀴 하나 최대 속도
#define FRONT_SLOW_CM          35   // 앞이 이 거리 이내면 SPEED_SLOW
#define TRIM_L_PCT             100  // 직진 왼쪽 출력 비율 % (오른쪽으로 쏠리면 낮춤)
#define TRIM_R_PCT             55   // 직진 오른쪽 출력 비율 % (왼쪽으로 쏠리면 낮춤)


/* --- 코너 판단 (cm) --- */
#define FRONT_CORNER_CM        20   // 앞이 이 거리 이내면 정지 후 판단
#define SIDE_OPEN_CM           20   // 이 이상이면 "열림"
#define SIDE_WALL_CM           15   // 이 이하면 "벽"
#define TURN_DIFF_MIN_CM       3    // 열림/벽 조건이 안 맞을 때, 좌우 차이가 이 이상이면 더 먼 쪽으로 회전
#define DEFAULT_TURN_RIGHT     0    // 끝까지 못 정하고 좌우가 같으면 회전 방향 (0: 왼쪽)
#define FRONT_CLEAR_CM         20   // 회전 후 앞이 이 이상이면 직진

/* --- 90도 회전 --- */
#define PIVOT_SPEED            400  // 제자리 회전 속도 (좌우 반대 방향)
#define PIVOT_90_MS            630  // 90도 회전 시간 (TEST "90도 회전" 4번 = 360도가 되게 맞춤)

/* --- 정지 후 측정 --- */
#define STOP_SETTLE_MS         150  // 멈추고 이 시간 뒤에 잰 값만 사용
#define MEAS_WAIT_MAX_MS       500  // 세 센서 새 값을 기다리는 최대 시간

/* --- 복구 (후진) --- */
#define FRONT_TOUCH_CM         3    // 멈춰서 잰 앞이 이 이하면 벽에 붙은 것 -> 후진
#define REVERSE_TARGET_CM      10   // 앞이 이 이상(제대로 잰 값)이 될 때까지 후진
#define FRONT_VALID_MAX_CM     100  // 후진 중 이 이상은 "못 잰 값"으로 보고 인정 안 함
#define REVERSE_MIN_MS         150  // 최소 후진 시간
#define REVERSE_MAX_MS         1000 // 최대 후진 시간
#define SPEED_REVERSE          300  // 후진 속도
#define REVERSE_MAX_COUNT      2    // 같은 곳에서 후진 최대 횟수
#define REVERSE_RESET_MS       1000 // 직진이 이 시간 이상 이어지면 후진 횟수 초기화

/* --- TEST MODE --- */
#define TEST_PIVOT_REST_MS     1500 // 90도 회전 뒤 정지 시간
#define TEST_STR_WAIT_MS       1000 // 3초 직진 시작 전 대기
#define TEST_STR_RUN_MS        3000 // 3초 직진 시간

/* ================================================================ */

#define SENS_L  DIST_LEFT
#define SENS_R  DIST_RIGHT
#define SENS_C  DIST_CENTER

typedef enum {RACE_STOP, RACE_RUN, RACE_TEST} race_state_t;                 // 모드
typedef enum {TEST_SUB_PIVOT, TEST_SUB_STRAIGHT} test_sub_t;               // TEST 종류
typedef enum {TEST_PIVOT_ON, TEST_PIVOT_REST,
              TEST_STR_WAIT, TEST_STR_ON, TEST_STR_DONE} test_phase_t;     // TEST 진행 단계

typedef enum {
	DRV_STRAIGHT,      // 직진 (좌우 출력 비율 고정)
	DRV_STOPPING,      // 정지 -> 세 센서 새로 재기 -> 판단
	DRV_TURN,          // 90도 제자리 회전
	DRV_TURN_CHECK,    // 회전 후 정지 -> 새로 재기 -> 확인
	DRV_REVERSE        // 후진 (복구)
} drive_state_t;

extern TIM_HandleTypeDef htim3;

static motor_t motor_l, motor_r;
static race_state_t race_state = RACE_STOP;
static bool     lcd_need_update = true;               // LCD 1번째 줄 다시 쓰기
static int16_t  speed_max = SPEED_MAX_DEFAULT;        // 직진 속도 (UART 로 변경 가능)

static drive_state_t drive_state = DRV_STRAIGHT;
static uint32_t drive_state_start_ms = 0;             // 현재 주행 상태 시작 시각
static bool     turn_right = false;                   // 이번 회전 방향
static uint8_t  reverse_count = 0;                    // 같은 곳에서 후진한 횟수

/* 정지 후 측정 */
static bool     meas_armed = false;                   // 측정 횟수 기준을 잡았는지
static uint32_t meas_cnt[DIST_SENSOR_NUM];            // 기준 시점의 측정 횟수
static int16_t  fresh_l = DIST_FAR_CM, fresh_c = DIST_FAR_CM, fresh_r = DIST_FAR_CM;   // 멈춰서 새로 잰 값

/* TEST MODE */
static uint32_t     test_start_ms = 0;
static test_sub_t   test_sub = TEST_SUB_PIVOT;
static test_phase_t test_phase = TEST_PIVOT_ON;

/* ---------------- 공통 ---------------- */

static int16_t clamp16(int32_t v, int32_t lo, int32_t hi)
{
	if (v < lo) return (int16_t)lo;
	if (v > hi) return (int16_t)hi;
	return (int16_t)v;
}

/* 가장 최근 측정값 (무응답/먼 값 = 200) */
static int16_t read_cm(dist_sensor_t id)
{
	uint16_t cm = Dist_get_last_cm(id);
	if (cm > DIST_FAR_CM) {
		cm = DIST_FAR_CM;
	}
	return (int16_t)cm;
}

static void motors_stop(void)
{
	motor_drive(&motor_l, 0);
	motor_drive(&motor_r, 0);
}

/* 주행 상태 바꾸기 (시작 시각 기록, LCD 갱신 요청) */
static void set_drive_state(drive_state_t s, uint32_t now)
{
	if (drive_state != s) {
		lcd_need_update = true;
	}
	drive_state = s;
	drive_state_start_ms = now;
	meas_armed = false;
}

/* 멈춘 뒤 STOP_SETTLE_MS 가 지나고, 세 센서가 모두 한 번씩 새로 쟀으면 true (최대 MEAS_WAIT_MAX_MS 더)
 * true 일 때 fresh_l / fresh_c / fresh_r 에 그 값이 들어감 */
static bool fresh_ready(uint32_t now)
{
	uint32_t waited = now - drive_state_start_ms;
	bool ready = false;

	if (!meas_armed) {
		if (waited >= STOP_SETTLE_MS) {                       // 흔들림이 멈춘 시점의 측정 횟수를 기준으로
			for (int i = 0; i < DIST_SENSOR_NUM; i++) {
				meas_cnt[i] = Dist_get_update_count((dist_sensor_t)i);
			}
			meas_armed = true;
		}
	}
	else {
		ready = true;                                         // 세 센서 모두 기준 이후에 새로 쟀는지
		for (int i = 0; i < DIST_SENSOR_NUM; i++) {
			if (Dist_get_update_count((dist_sensor_t)i) == meas_cnt[i]) {
				ready = false;
			}
		}
	}
	if (waited >= (STOP_SETTLE_MS + MEAS_WAIT_MAX_MS)) {
		ready = true;                                         // 센서가 늦으면 시간 초과로 진행
	}
	if (ready) {
		fresh_l = read_cm(SENS_L);
		fresh_c = read_cm(SENS_C);
		fresh_r = read_cm(SENS_R);
		meas_armed = false;
		drive_state_start_ms = now - STOP_SETTLE_MS;          // 이미 멈춰 있으니 다음 측정은 대기 없이
	}
	return ready;
}

/* ---------------- LCD 1번째 줄 ---------------- */

static void lcd_show_state(void)
{
	const char *txt;

	if (race_state == RACE_RUN) {
		switch (drive_state) {
		case DRV_STRAIGHT:   txt = "RUN : STRAIGHT  "; break;
		case DRV_STOPPING:   txt = "RUN : MEASURE   "; break;
		case DRV_TURN:       txt = turn_right ? "RUN : TURN R    " : "RUN : TURN L    "; break;
		case DRV_TURN_CHECK: txt = "RUN : CHECK     "; break;
		case DRV_REVERSE:    txt = "RUN : REVERSE   "; break;
		default:             txt = "RUN             "; break;
		}
	}
	else if (race_state == RACE_TEST) {
		switch (test_phase) {
		case TEST_PIVOT_ON:   txt = "TEST PIVOT 90 ON"; break;
		case TEST_PIVOT_REST: txt = "TEST PIVOT 90 --"; break;
		case TEST_STR_WAIT:   txt = "TEST STRAIGHT RD"; break;
		case TEST_STR_ON:     txt = "TEST STRAIGHT ON"; break;
		case TEST_STR_DONE:   txt = "TEST STRAIGHT --"; break;
		default:              txt = "TEST MODE  ---  "; break;
		}
	}
	else {
		txt = "RACE : STOP     ";
	}

	if (osMutexWait(lcdMutexHandle, osWaitForever) == osOK) {
		Lcd_writeStringXY(0, 0, (char *)txt);
		osMutexRelease(lcdMutexHandle);
	}
}

/* ---------------- 모드 전환 / 명령 ---------------- */

/* 모드 바꾸기: 모터 정지, 주행 상태를 직진부터 다시 */
static void set_race_state(race_state_t new_state)
{
	if (race_state != new_state) {
		race_state = new_state;
		lcd_need_update = true;
		motors_stop();
		drive_state = DRV_STRAIGHT;
		drive_state_start_ms = HAL_GetTick();
		meas_armed = false;
		reverse_count = 0;
		if (race_state == RACE_TEST) {
			test_sub = TEST_SUB_PIVOT;                 // TEST 는 90도 회전부터
			test_start_ms = HAL_GetTick();
			test_phase = TEST_PIVOT_ON;
		}
	}
}

/* TEST 버튼: 90도 회전 <-> 3초 직진 */
static void test_button(void)
{
	motors_stop();
	if (test_sub == TEST_SUB_PIVOT) {
		test_sub = TEST_SUB_STRAIGHT;
		test_phase = TEST_STR_WAIT;
	}
	else {
		test_sub = TEST_SUB_PIVOT;
		test_phase = TEST_PIVOT_ON;
	}
	test_start_ms = HAL_GetTick();
	lcd_need_update = true;
}

/* 버튼 / UART 명령 (기다리지 않고 확인만) */
static void handle_commands(void)
{
	osEvent btn_evt = osMessageGet(btnQueHandle, 0);
	if (btn_evt.status == osEventMessage) {
		if (btn_evt.value.v == BTN_RUN_STOP) {               // PC1: STOP -> RUN, 그 외 -> STOP
			set_race_state((race_state == RACE_STOP) ? RACE_RUN : RACE_STOP);
		}
		else if (btn_evt.value.v == BTN_LEFT) {              // PC0: STOP -> TEST, TEST 안에서는 다음 테스트
			if (race_state == RACE_STOP) {
				set_race_state(RACE_TEST);
			}
			else if (race_state == RACE_TEST) {
				test_button();
			}
		}
	}

	osEvent comm_evt = osMessageGet(commQueueHandle, 0);
	if (comm_evt.status == osEventMessage) {
		comm_data_t *p = (comm_data_t *)comm_evt.value.p;
		if (p != NULL) {
			if (p->status == COMM_RUN) {
				set_race_state(RACE_RUN);
			}
			else if (p->status == COMM_STOP) {
				set_race_state(RACE_STOP);
			}
			else if (p->status == COMM_SPEED) {
				speed_max = clamp16(p->speed, SPEED_SLOW, SPEED_LIMIT);
			}
		}
	}
}

/* ---------------- 주행 출력 ---------------- */

/* 직진 출력: 좌우 출력 비율 적용 (직진 / TEST 3초 직진 전용) */
static void drive_forward_trim(int16_t left, int16_t right)
{
	motor_drive(&motor_l, (int16_t)((int32_t)left  * TRIM_L_PCT / 100));
	motor_drive(&motor_r, (int16_t)((int32_t)right * TRIM_R_PCT / 100));
}

/* 제자리 회전: 바깥 바퀴 전진, 안쪽 바퀴 후진 */
static void drive_pivot(bool right)
{
	if (right) {
		motor_drive(&motor_l,  PIVOT_SPEED);
		motor_drive(&motor_r, -PIVOT_SPEED);
	}
	else {
		motor_drive(&motor_l, -PIVOT_SPEED);
		motor_drive(&motor_r,  PIVOT_SPEED);
	}
}

/* 직진: 앞이 가까우면 느리게 + 좌우 출력 비율 (조향 없음) */
static void drive_straight(int16_t c)
{
	int16_t base = (c <= FRONT_SLOW_CM) ? SPEED_SLOW : speed_max;
	drive_forward_trim(base, base);
}

/* 후진 시작 (같은 곳에서 REVERSE_MAX_COUNT 번을 넘으면 하지 않고 false) */
static bool start_reverse(uint32_t now)
{
	if (reverse_count >= REVERSE_MAX_COUNT) {
		return false;
	}
	reverse_count++;
	set_drive_state(DRV_REVERSE, now);
	return true;
}

/* 회전 시작 */
static void start_turn(bool right, uint32_t now)
{
	turn_right = right;
	set_drive_state(DRV_TURN, now);
	drive_pivot(turn_right);
}

/* 멈춰서 잰 값(fresh_*)으로 다음 동작 결정 (위에서부터 먼저 맞는 것) */
static void decide_next(uint32_t now)
{
	if ((fresh_c <= FRONT_TOUCH_CM) && start_reverse(now)) {             // 1) 앞이 붙음 -> 후진
		return;
	}
	if (fresh_c > FRONT_CORNER_CM) {                                       // 2) 코너 아님 -> 직진
		set_drive_state(DRV_STRAIGHT, now);
		return;
	}
	if ((fresh_l >= SIDE_OPEN_CM) && (fresh_r <= SIDE_WALL_CM)) {          // 3) 왼쪽 열림 + 오른쪽 벽
		start_turn(false, now);
		return;
	}
	if ((fresh_r >= SIDE_OPEN_CM) && (fresh_l <= SIDE_WALL_CM)) {          // 4) 오른쪽 열림 + 왼쪽 벽
		start_turn(true, now);
		return;
	}
	int16_t diff = fresh_l - fresh_r;
	if ((diff >= TURN_DIFF_MIN_CM) || (diff <= -TURN_DIFF_MIN_CM)) {       // 5) 좌우 차이가 확실 -> 더 먼 쪽
		start_turn(fresh_r > fresh_l, now);
		return;
	}
	if (start_reverse(now)) {                                              // 6) 좌우 비슷 -> 후진 후 다시
		return;
	}
	if (fresh_r != fresh_l) {                                              // 7) 후진을 다 씀 -> 더 먼 쪽
		start_turn(fresh_r > fresh_l, now);
	}
	else {
		start_turn(DEFAULT_TURN_RIGHT != 0, now);                          //    같으면 기본 방향
	}
}

/* ---------------- RUN 주행 상태 머신 (10ms 마다) ---------------- */

static void race_control(void)
{
	uint32_t now = HAL_GetTick();
	uint32_t elapsed = now - drive_state_start_ms;

	switch (drive_state)
	{
	case DRV_STRAIGHT:
	{
		int16_t c = read_cm(SENS_C);
		if (elapsed >= REVERSE_RESET_MS) {
			reverse_count = 0;                         // 충분히 직진했으면 후진 횟수 초기화
		}
		if (c <= FRONT_CORNER_CM) {                    // 앞 벽 -> 정지 후 측정·판단
			motors_stop();
			set_drive_state(DRV_STOPPING, now);
			break;
		}
		drive_straight(c);
		break;
	}

	case DRV_STOPPING:
		motors_stop();
		if (fresh_ready(now)) {
			decide_next(now);
		}
		break;

	case DRV_TURN:
		if (elapsed >= PIVOT_90_MS) {                  // 정해진 시간만큼 돌면 90도
			motors_stop();
			set_drive_state(DRV_TURN_CHECK, now);
			break;
		}
		drive_pivot(turn_right);
		break;

	case DRV_TURN_CHECK:
		motors_stop();
		if (fresh_ready(now)) {
			if (fresh_c >= FRONT_CLEAR_CM) {
				set_drive_state(DRV_STRAIGHT, now);    // 앞이 트임 -> 직진
			}
			else {
				decide_next(now);                      // 앞이 막힘 -> 다시 판단 (한 번 더 회전 / 후진)
			}
		}
		break;

	case DRV_REVERSE:
	{
		int16_t c = read_cm(SENS_C);
		bool front_ok = (c >= REVERSE_TARGET_CM) && (c < FRONT_VALID_MAX_CM);   // 제대로 잰 10cm 이상
		if (((elapsed >= REVERSE_MIN_MS) && front_ok) || (elapsed >= REVERSE_MAX_MS)) {
			motors_stop();
			set_drive_state(DRV_STOPPING, now);        // 멈춰서 다시 측정·판단
			break;
		}
		motor_drive(&motor_l, -SPEED_REVERSE);
		motor_drive(&motor_r, -SPEED_REVERSE);
		break;
	}

	default:
		set_drive_state(DRV_STRAIGHT, now);
		break;
	}
}

/* ---------------- TEST MODE ----------------
 *  90도 회전: PIVOT_90_MS 회전 -> 1.5초 정지 반복 (4번에 360도가 되게 PIVOT_90_MS 조정)
 *  3초 직진 : 1초 대기 -> 조향 없이 3초 직진 -> 정지
 *             왼쪽으로 쏠리면 TRIM_R_PCT, 오른쪽으로 쏠리면 TRIM_L_PCT 를 낮춤
 */
static void test_control(void)
{
	uint32_t elapsed = HAL_GetTick() - test_start_ms;
	test_phase_t phase;

	if (test_sub == TEST_SUB_STRAIGHT) {
		if (elapsed < TEST_STR_WAIT_MS)                          phase = TEST_STR_WAIT;
		else if (elapsed < TEST_STR_WAIT_MS + TEST_STR_RUN_MS)   phase = TEST_STR_ON;
		else                                                     phase = TEST_STR_DONE;
	}
	else {
		uint32_t t = elapsed % (PIVOT_90_MS + TEST_PIVOT_REST_MS);
		phase = (t < PIVOT_90_MS) ? TEST_PIVOT_ON : TEST_PIVOT_REST;
	}

	if (phase != test_phase) {
		test_phase = phase;
		lcd_need_update = true;
	}

	switch (phase) {
	case TEST_PIVOT_ON:
		drive_pivot(true);                             // 오른쪽 제자리 회전
		break;
	case TEST_STR_ON:
		drive_forward_trim(speed_max, speed_max);      // 조향 없음, 출력 비율만
		break;
	default:
		motors_stop();
		break;
	}
}

/* ---------------------------------------------------------------- */

void motor_control_task_init(void)
{
#if MOTOR_LR_SWAP
	motor_init(&motor_l, &htim3, TIM_CHANNEL_3, GPIOA, GPIO_PIN_5, GPIOA, GPIO_PIN_6);
	motor_init(&motor_r, &htim3, TIM_CHANNEL_1, GPIOB, GPIO_PIN_6, GPIOA, GPIO_PIN_7);
#else
	motor_init(&motor_r, &htim3, TIM_CHANNEL_3, GPIOA, GPIO_PIN_5, GPIOA, GPIO_PIN_6);
	motor_init(&motor_l, &htim3, TIM_CHANNEL_1, GPIOB, GPIO_PIN_6, GPIOA, GPIO_PIN_7);
#endif
	motor_set_duty_min(&motor_l, MOTOR_DUTY_MIN);
	motor_set_duty_min(&motor_r, MOTOR_DUTY_MIN);
	motor_set_kick(&motor_l, MOTOR_KICK_DUTY, MOTOR_KICK_MS);
	motor_set_kick(&motor_r, MOTOR_KICK_DUTY, MOTOR_KICK_MS);

	motors_stop();
	race_state = RACE_STOP;
	drive_state = DRV_STRAIGHT;
	drive_state_start_ms = HAL_GetTick();
	lcd_need_update = true;

	osDelay(300);           // defaultTask 의 Lcd_init() 이 끝난 뒤 표시하기 위함
}

/* 10ms 마다 호출: 명령 처리 -> LCD -> 모드별 제어 */
void motor_control_task(void)
{
	handle_commands();

	if (lcd_need_update) {
		lcd_need_update = false;
		lcd_show_state();
	}

	if (race_state == RACE_RUN) {
		race_control();
	}
	else if (race_state == RACE_TEST) {
		test_control();
	}
	else {
		motors_stop();
	}
}
