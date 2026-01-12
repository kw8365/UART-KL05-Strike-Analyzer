
#include "MKL05Z4.h"
#include <stdint.h>
#include <stdbool.h>

extern "C" { extern uint32_t SystemCoreClock; void SystemCoreClockUpdate(void); }

#ifndef PORT_PCR_ODE_MASK
#define PORT_PCR_ODE_MASK (1u<<5)
#endif
#ifndef I2C_S_ARBL_MASK
#define I2C_S_ARBL_MASK (1u<<4)
#endif
#ifndef I2C_S_BUSY_MASK
#define I2C_S_BUSY_MASK (1u<<5)
#endif

static inline void delay_cycles(volatile uint32_t c){ while(c--){ __NOP(); } }

static void UART0_Init(uint32_t baud){
  SystemCoreClockUpdate();
  SIM->SCGC5 |= SIM_SCGC5_PORTB_MASK;
  SIM->SCGC4 |= SIM_SCGC4_UART0_MASK;

  SIM->SOPT5 &= ~(SIM_SOPT5_UART0TXSRC_MASK | SIM_SOPT5_UART0RXSRC_MASK);
  SIM->SOPT2  = (SIM->SOPT2 & ~SIM_SOPT2_UART0SRC_MASK) | SIM_SOPT2_UART0SRC(1);

  PORTB->PCR[1] = PORT_PCR_MUX(2);
  PORTB->PCR[2] = PORT_PCR_MUX(2);

  UART0->C2 = 0;
  UART0->C4 = (UART0->C4 & ~UART0_C4_OSR_MASK) | UART0_C4_OSR(15);

  uint32_t uart_clk = SystemCoreClock;
  uint32_t sbr = (uart_clk + (baud*8u)) / (baud*16u);
  if(sbr==0) sbr=1;
  if(sbr>0x1FFF) sbr=0x1FFF;

  UART0->BDH = (UART0->BDH & ~UART0_BDH_SBR_MASK) | UART0_BDH_SBR((sbr>>8)&0x1F);
  UART0->BDL = (uint8_t)(sbr & 0xFF);

  UART0->C1 = 0;
  UART0->C2 = UART0_C2_TE_MASK | UART0_C2_RE_MASK;
}
static void UART0_Putc(char c){ while(!(UART0->S1 & UART0_S1_TDRE_MASK)){} UART0->D=(uint8_t)c; }
static void UART0_Puts(const char*s){ while(*s) UART0_Putc(*s++); }
static void UART0_PutU32(uint32_t v){
  char b[11]; int i=0;
  if(v==0){ UART0_Putc('0'); return; }
  while(v && i<10){ b[i++]=char('0'+(v%10)); v/=10; }
  while(i--) UART0_Putc(b[i]);
}
static void UART0_PutHex8(uint8_t x){
  const char*h="0123456789ABCDEF";
  UART0_Putc(h[(x>>4)&0xF]); UART0_Putc(h[x&0xF]);
}

#define LED_PORT PTB
#define LED_PIN  8
static void LED_Init(void){
  SIM->SCGC5 |= SIM_SCGC5_PORTB_MASK;
  PORTB->PCR[LED_PIN]=PORT_PCR_MUX(1);
  LED_PORT->PDDR |= (1u<<LED_PIN);
  LED_PORT->PSOR  = (1u<<LED_PIN);
}
static inline void LED_On(void){  LED_PORT->PCOR=(1u<<LED_PIN); }
static inline void LED_Off(void){ LED_PORT->PSOR=(1u<<LED_PIN); }

static bool I2C0_WaitIICIF(uint32_t t){
  while(!(I2C0->S & I2C_S_IICIF_MASK)){ if(!t--) return false; }
  I2C0->S |= I2C_S_IICIF_MASK;
  if(I2C0->S & I2C_S_ARBL_MASK) I2C0->S |= I2C_S_ARBL_MASK;
  return true;
}
static bool I2C0_WaitBusIdle(uint32_t t){
  while(I2C0->S & I2C_S_BUSY_MASK){ if(!t--) return false; }
  return true;
}
static void I2C0_StopAndWait(void){
  I2C0->C1 &= ~(I2C_C1_MST_MASK|I2C_C1_TX_MASK|I2C_C1_TXAK_MASK);
  (void)I2C0_WaitBusIdle(800000u);
  delay_cycles(20000);
}
static void I2C0_RecoverBus(void){
  I2C0->C1 &= ~I2C_C1_IICEN_MASK;

  SIM->SCGC5 |= SIM_SCGC5_PORTB_MASK;
  PORTB->PCR[3]=PORT_PCR_MUX(1)|PORT_PCR_ODE_MASK|PORT_PCR_PE_MASK|PORT_PCR_PS_MASK;
  PORTB->PCR[4]=PORT_PCR_MUX(1)|PORT_PCR_ODE_MASK|PORT_PCR_PE_MASK|PORT_PCR_PS_MASK;

  PTB->PDDR |=  (1u<<3);
  PTB->PDDR &= ~(1u<<4);

  for(int i=0;i<9;i++){
    PTB->PCOR=(1u<<3); delay_cycles(2000);
    PTB->PSOR=(1u<<3); delay_cycles(2000);
  }

  PTB->PDDR |= (1u<<4);
  PTB->PCOR=(1u<<4); delay_cycles(2000);
  PTB->PSOR=(1u<<3); delay_cycles(2000);
  PTB->PSOR=(1u<<4); delay_cycles(2000);

  PORTB->PCR[3]=PORT_PCR_MUX(2)|PORT_PCR_ODE_MASK|PORT_PCR_PE_MASK|PORT_PCR_PS_MASK;
  PORTB->PCR[4]=PORT_PCR_MUX(2)|PORT_PCR_ODE_MASK|PORT_PCR_PE_MASK|PORT_PCR_PS_MASK;

  I2C0->C1 = I2C_C1_IICEN_MASK;
  delay_cycles(20000);
}
static void I2C0_Init_Slowest(void){
  SIM->SCGC5 |= SIM_SCGC5_PORTB_MASK;
  SIM->SCGC4 |= SIM_SCGC4_I2C0_MASK;

  PORTB->PCR[3]=PORT_PCR_MUX(2)|PORT_PCR_ODE_MASK|PORT_PCR_PE_MASK|PORT_PCR_PS_MASK;
  PORTB->PCR[4]=PORT_PCR_MUX(2)|PORT_PCR_ODE_MASK|PORT_PCR_PE_MASK|PORT_PCR_PS_MASK;

  I2C0->C1=0;
  I2C0->F=(2u<<6)|0x3F;
#ifdef I2C_FLT_FLT_MASK
  I2C0->FLT = I2C_FLT_FLT(4);
#endif
  I2C0->C1=I2C_C1_IICEN_MASK;
}
static bool I2C0_Start(uint8_t addr7,bool read){
  if(!I2C0_WaitBusIdle(200000u)){
    I2C0_RecoverBus();
    if(!I2C0_WaitBusIdle(200000u)) return false;
  }
  I2C0->C1 |= I2C_C1_MST_MASK|I2C_C1_TX_MASK;
  I2C0->D = (uint8_t)((addr7<<1) | (read?1u:0u));
  if(!I2C0_WaitIICIF(400000u)){ I2C0_StopAndWait(); return false; }
  if(I2C0->S & I2C_S_RXAK_MASK){ I2C0_StopAndWait(); return false; }
  return true;
}
static bool I2C0_WriteByte(uint8_t d){
  I2C0->D=d;
  if(!I2C0_WaitIICIF(400000u)) return false;
  return (I2C0->S & I2C_S_RXAK_MASK)==0;
}
static bool I2C0_Read1(uint8_t*val){
  I2C0->C1 &= ~I2C_C1_TX_MASK;
  I2C0->C1 |= I2C_C1_TXAK_MASK;
  volatile uint8_t dummy=I2C0->D; (void)dummy;
  if(!I2C0_WaitIICIF(400000u)){ I2C0_StopAndWait(); return false; }
  I2C0_StopAndWait();
  *val=I2C0->D;
  return true;
}

static const uint8_t MPU_ADDR=0x68;

static bool MPU_ReadReg(uint8_t reg,uint8_t*val){
  if(!I2C0_Start(MPU_ADDR,false)) return false;
  if(!I2C0_WriteByte(reg)){ I2C0_StopAndWait(); return false; }
  I2C0_StopAndWait();
  if(!I2C0_Start(MPU_ADDR,true)) return false;
  return I2C0_Read1(val);
}
static bool MPU_WriteReg(uint8_t reg,uint8_t val){
  if(!I2C0_Start(MPU_ADDR,false)) return false;
  if(!I2C0_WriteByte(reg)){ I2C0_StopAndWait(); return false; }
  if(!I2C0_WriteByte(val)){ I2C0_StopAndWait(); return false; }
  I2C0_StopAndWait();
  return true;
}

static bool ProbeRetry(uint8_t addr7, int tries){
  while(tries--){
    bool ok = I2C0_Start(addr7,false);
    I2C0_StopAndWait();
    if(ok) return true;
    delay_cycles(300000);
  }
  return false;
}

static bool MPU_Init_200Hz(void){
  if(!MPU_WriteReg(0x6B,0x00)) return false; // wake
  delay_cycles(800000);
  if(!MPU_WriteReg(0x1C,0x10)) return false; // accel +/-8g
  if(!MPU_WriteReg(0x1A,0x03)) return false; // DLPF
  if(!MPU_WriteReg(0x19,0x04)) return false; // 200Hz
  return true;
}

/* ================= PIT @200Hz ================= */
static volatile uint32_t g_tick=0;
static volatile bool g_due=false;

extern "C" void PIT_IRQHandler(void){
  if(PIT->CHANNEL[0].TFLG & PIT_TFLG_TIF_MASK){
    PIT->CHANNEL[0].TFLG = PIT_TFLG_TIF_MASK;
    g_tick++; g_due=true;
  }
}
static void PIT_Init_Hz(uint32_t hz){
  SIM->SCGC6 |= SIM_SCGC6_PIT_MASK;
  PIT->MCR=0;
  SystemCoreClockUpdate();
  uint32_t pit_clk=SystemCoreClock;
  uint32_t ldval=(pit_clk/hz);
  if(ldval>0) ldval -= 1;
  PIT->CHANNEL[0].LDVAL=ldval;
  PIT->CHANNEL[0].TCTRL = PIT_TCTRL_TIE_MASK;
  NVIC_ClearPendingIRQ(PIT_IRQn);
  NVIC_EnableIRQ(PIT_IRQn);
  PIT->CHANNEL[0].TCTRL |= PIT_TCTRL_TEN_MASK;
}

static inline uint32_t sq32(int32_t x){ return (uint32_t)(x*x); }
static inline uint32_t udiff32(uint32_t a,uint32_t b){ return (a>b)?(a-b):(b-a); }

static uint32_t clamp_u32(uint32_t v, uint32_t lo, uint32_t hi){
  if(v < lo) return lo;
  if(v > hi) return hi;
  return v;
}

static uint32_t score_from_features(uint32_t peakImp, uint32_t impulseSum){
  uint32_t peakScore = peakImp / 1000000u;
  peakScore = clamp_u32(peakScore, 0, 100);

  uint32_t impScore = impulseSum / 30000000u; 
  impScore = clamp_u32(impScore, 0, 100);

  uint32_t score = (peakScore * 70u + impScore * 30u) / 100u;
  if(score > 100u) score = 100u;
  return score;
}

static void print_feedback(uint32_t peakImp, uint32_t impulseSum, uint32_t durationTicks, uint32_t riseTicks){
  uint32_t rise = (riseTicks == 0) ? 1 : riseTicks;
  uint32_t sharpness = peakImp / rise; 
  
  uint32_t follow = (peakImp == 0) ? 0 : (impulseSum / (peakImp)); 

  const uint32_t LOW_PEAK      = 15000000u;
  const uint32_t HIGH_PEAK     = 60000000u;

  const uint32_t HIGH_SHARP    = 6000000u; 
  const uint32_t LOW_SHARP     = 2500000u;

  const uint32_t LONG_DUR      = 18u;      
  const uint32_t VERY_LONG_DUR = 30u;       

  const uint32_t GOOD_FOLLOW   = 16u;       
  const uint32_t PUSHY_FOLLOW  = 28u;

  bool said=false;

  if(sharpness >= HIGH_SHARP && peakImp <= LOW_PEAK){
    UART0_Puts("Feedback: Snappy but low power. Try driving through the target.\r\n");
    said=true;
  }

  if(!said && peakImp >= HIGH_PEAK && (durationTicks >= LONG_DUR) && (sharpness <= LOW_SHARP)){
    UART0_Puts("Feedback: Heavy but slow. Try snapping faster into the strike.\r\n");
    said=true;
  }

  if(!said && (durationTicks >= VERY_LONG_DUR) && peakImp < HIGH_PEAK){
    UART0_Puts("Feedback: Too much pushing. Aim for a cleaner pop (shorter contact).\r\n");
    said=true;
  }

  if(!said && (follow >= GOOD_FOLLOW) && peakImp >= LOW_PEAK){
    UART0_Puts("Feedback: Good follow-through. Nice drive after contact.\r\n");
    said=true;
  }

  if(!said){
    UART0_Puts("Feedback: Solid hit. Try repeating and improving consistency.\r\n");
  }

  if(peakImp >= HIGH_PEAK && sharpness >= HIGH_SHARP){
    UART0_Puts("Bonus: Fast AND powerful. That's the sweet spot.\r\n");
  }
}

enum State { ST_CALIBRATE, ST_CD3, ST_CD2, ST_CD1, ST_ARMED, ST_CAPTURE, ST_REPORT };

int main(void){
  UART0_Init(115200);
  LED_Init(); LED_Off();
  I2C0_Init_Slowest();

  UART0_Puts("\r\nMPU6050 PUNCH COACH (countdown + feedback)\r\n");

  delay_cycles(12000000);

  bool probe_ok = ProbeRetry(0x68, 6);
  UART0_Puts("Probe 0x68="); UART0_Puts(probe_ok ? "YES\r\n" : "NO\r\n");

  uint8_t who=0;
  UART0_Puts("WHO_AM_I=");
  if(MPU_ReadReg(0x75,&who)){ UART0_Puts("0x"); UART0_PutHex8(who); }
  else UART0_Puts("FAIL");
  UART0_Puts("\r\n");

  if(!MPU_Init_200Hz()){
    UART0_Puts("MPU init FAIL\r\n");
    while(1){}
  }
  UART0_Puts("MPU init OK. PIT 200Hz.\r\n");

  const uint32_t SAMPLE_HZ = 200;
  PIT_Init_Hz(SAMPLE_HZ);

  const uint32_t ONE_SEC   = SAMPLE_HZ;
  const uint32_t CAL_TIME  = 2 * ONE_SEC;
  const uint32_t ARM_TIME  = 3 * ONE_SEC;
  const uint32_t CAP_TIME  = ONE_SEC / 4; 

  const uint32_t TRIG_IMP     = 3000000u;

  const uint32_t CONTACT_IMP  = 1200000u;

  State st = ST_CALIBRATE;
  uint32_t st_tick = g_tick;

  uint32_t base2 = 0;

  uint32_t peakImp = 0;
  uint32_t impulseSum = 0;
  uint32_t durationTicks = 0;
  uint32_t riseTicks = 0;
  uint32_t ticksSinceTrigger = 0;

  UART0_Puts("Hold still: calibrating 2s...\r\n");

  while(1){
    if(!g_due) continue;
    g_due=false;

    uint8_t hx,lx,hy,ly,hz,lz;
    bool ok =
      MPU_ReadReg(0x3B,&hx)&&MPU_ReadReg(0x3C,&lx)&&
      MPU_ReadReg(0x3D,&hy)&&MPU_ReadReg(0x3E,&ly)&&
      MPU_ReadReg(0x3F,&hz)&&MPU_ReadReg(0x40,&lz);
    if(!ok) continue;

    int16_t ax=(int16_t)((uint16_t(hx)<<8)|uint16_t(lx));
    int16_t ay=(int16_t)((uint16_t(hy)<<8)|uint16_t(ly));
    int16_t az=(int16_t)((uint16_t(hz)<<8)|uint16_t(lz));

    uint32_t mag2 = sq32(ax)+sq32(ay)+sq32(az);
    if(base2==0) base2 = mag2;

    uint32_t imp = udiff32(mag2, base2);

    switch(st){
      case ST_CALIBRATE: {
        base2 = (base2*15u + mag2) / 16u;
        if(g_tick - st_tick >= CAL_TIME){
          UART0_Puts("Calibrated. base2="); UART0_PutU32(base2); UART0_Puts("\r\n");
          st = ST_CD3; st_tick = g_tick;
          UART0_Puts("3...\r\n");
        }
      } break;

      case ST_CD3:
        if(g_tick - st_tick >= ONE_SEC){ st = ST_CD2; st_tick = g_tick; UART0_Puts("2...\r\n"); }
        break;

      case ST_CD2:
        if(g_tick - st_tick >= ONE_SEC){ st = ST_CD1; st_tick = g_tick; UART0_Puts("1...\r\n"); }
        break;

      case ST_CD1:
        if(g_tick - st_tick >= ONE_SEC){
          UART0_Puts("PUNCH!\r\n");
          st = ST_ARMED; st_tick = g_tick;

          peakImp = 0;
          impulseSum = 0;
          durationTicks = 0;
          riseTicks = 0;
          ticksSinceTrigger = 0;

          LED_On();
        }
        break;

      case ST_ARMED: {
        if(imp > TRIG_IMP){
          peakImp = imp;
          impulseSum = imp;
          durationTicks = (imp > CONTACT_IMP) ? 1u : 0u;
          riseTicks = 0;
          ticksSinceTrigger = 0;
          st = ST_CAPTURE; st_tick = g_tick;
        } else if(g_tick - st_tick >= ARM_TIME){
          LED_Off();
          UART0_Puts("No punch detected. Recalibrating...\r\n");
          st = ST_CALIBRATE; st_tick = g_tick;
          UART0_Puts("Hold still: calibrating 2s...\r\n");
        }
      } break;

      case ST_CAPTURE: {
        ticksSinceTrigger++;

        impulseSum += imp;

        if(imp > CONTACT_IMP) durationTicks++;

        if(imp > peakImp){
          peakImp = imp;
          riseTicks = ticksSinceTrigger; 
        }

        if(g_tick - st_tick >= CAP_TIME){
          st = ST_REPORT;
        }
      } break;

      case ST_REPORT: {
        LED_Off();

        uint32_t score = score_from_features(peakImp, impulseSum);
        uint32_t sharpness = peakImp / ((riseTicks==0)?1u:riseTicks);

        UART0_Puts("HIT!\r\n");
        UART0_Puts("  peakImp="); UART0_PutU32(peakImp); UART0_Puts("\r\n");
        UART0_Puts("  impulseSum="); UART0_PutU32(impulseSum); UART0_Puts("\r\n");
        UART0_Puts("  durationTicks="); UART0_PutU32(durationTicks); UART0_Puts("\r\n");
        UART0_Puts("  riseTicks="); UART0_PutU32((riseTicks==0)?1u:riseTicks); UART0_Puts("\r\n");
        UART0_Puts("  sharpness="); UART0_PutU32(sharpness); UART0_Puts(" (imp/tick)\r\n");
        UART0_Puts("  score="); UART0_PutU32(score); UART0_Puts("/100\r\n");

        print_feedback(peakImp, impulseSum, durationTicks, (riseTicks==0)?1u:riseTicks);
        UART0_Puts("\r\n");

        st = ST_CALIBRATE; st_tick = g_tick;
        UART0_Puts("Hold still: calibrating 2s...\r\n");
      } break;
    }
  }
}

