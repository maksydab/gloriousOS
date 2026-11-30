#include "reactor.h"
#include "../../../drivers/display.h"
#include "../../../libs/util/info.h"
#include <stdio.h>

double x = 0;

// Reactor garbage stuff whatever whatnot thing
// Cross Sections
const char U235_Capture = 99;
const int U235_Fission = 583;
const char U238_Capture = 2;
const char H2_Scatter = 4;
const double C12_Capture = 0.002;
const int B10_Capture = 3840;
const double BARN = 1e-24;
const double N235 = 2.53e22;
const double N238 = 2.51e22;
const double NB10 = 5e21;

// Neutron diffusion directions
struct Direction {
    int x;
    int y;
};
const struct Direction directions[] = {
    {6, 0},
    {-6, 0},
    {0, 6},
    {0, -6}
};

// Fuel/Control Channel
struct Fuel{
    double kStep;
    double kEff;
};

enum RodMotion {
    IDLE,
    INSERT,
    WITHDRAW,
    SETTLE
};

struct RodState{
    double n; // local neutron population
    char p; // Rod position 00-48
    enum RodMotion state;
};

struct Rod{
    const char* key;
    struct RodState value;
};

// Constants
const double FullPowerFlux = 2.5e12;
struct Rod rods[] = {
    {"15-03", {100.0, 0, IDLE}},
    {"21-03", {100.0, 0, IDLE}},
    {"27-03", {100.0, 0, IDLE}},
    {"09-09", {100.0, 0, IDLE}},
    {"15-09", {100.0, 0, IDLE}},
    {"21-09", {100.0, 0, IDLE}},
    {"27-09", {100.0, 0, IDLE}},
    {"33-09", {100.0, 0, IDLE}},
    {"03-15", {100.0, 0, IDLE}},
    {"09-15", {100.0, 0, IDLE}},
    {"15-15", {100.0, 0, IDLE}},
    {"21-15", {100.0, 0, IDLE}},
    {"27-15", {100.0, 0, IDLE}},
    {"33-15", {100.0, 0, IDLE}},
    {"39-15", {100.0, 0, IDLE}},
    {"03-21", {100.0, 0, IDLE}},
    {"09-21", {100.0, 0, IDLE}},
    {"15-21", {100.0, 0, IDLE}},
    {"21-21", {100.0, 0, IDLE}},
    {"27-21", {100.0, 0, IDLE}},
    {"33-21", {100.0, 0, IDLE}},
    {"39-21", {100.0, 0, IDLE}},
    {"03-27", {100.0, 0, IDLE}},
    {"09-27", {100.0, 0, IDLE}},
    {"15-27", {100.0, 0, IDLE}},
    {"21-27", {100.0, 0, IDLE}},
    {"27-27", {100.0, 0, IDLE}},
    {"33-27", {100.0, 0, IDLE}},
    {"39-27", {100.0, 0, IDLE}},
    {"09-33", {100.0, 0, IDLE}},
    {"15-33", {100.0, 0, IDLE}},
    {"21-33", {100.0, 0, IDLE}},
    {"27-33", {100.0, 0, IDLE}},
    {"33-33", {100.0, 0, IDLE}},
    {"15-39", {100.0, 0, IDLE}},
    {"21-39", {100.0, 0, IDLE}},
    {"27-39", {100.0, 0, IDLE}}
};

#define DEF_ROD_COUNT (sizeof(rods) / sizeof(rods[0]))
int ROD_COUNT = DEF_ROD_COUNT;
#define DIRECT_W 320
#define DIRECT_H 200
#define TEXT_W 80
#define TEXT_H 50

// Non Constants
int waterMass = 75000;
double reactorWaterTemperature = 20;
double RRCAPercent = 0.05;
double RRCBPercent = 0.05;
int selectedRod = 10;
int secs = 0; // not actually seconds because lack of a functional dt
int annsecs = 0; // annunciator seconds
bool scrammed = false;

char strbuf[40];

// Stolen
// Float to Ascii
void ftoa(double value, char *buf, int decimals)
{
    int i = 0;

    if (value < 0) {
        buf[i++] = '-';
        value = -value;
    }

    unsigned long whole = (unsigned long)value;
    double frac = value - (double)whole;

    // Convert whole part
    char tmp[20];
    int j = 0;

    do {
        tmp[j++] = '0' + (whole % 10);
        whole /= 10;
    } while (whole > 0);

    while (j > 0)
        buf[i++] = tmp[--j];

    if (decimals > 0) {
        buf[i++] = '.';

        for (int d = 0; d < decimals; d++) {
            frac *= 10.0;
            int digit = (int)frac;
            buf[i++] = '0' + digit;
            frac -= digit;
        }
    }

    buf[i] = '\0';
}

// Integer to Ascii
char* itoa(int value, char* str, int base) {
    if (base < 2 || base > 36 || !str) {
        if (str) *str = '\0';
        return str;
    }

    char* ptr = str;
    char* low = str;
    unsigned int num;

    if (value < 0 && base == 10) {
        *ptr++ = '-';
        low = ptr;
        num = (unsigned int)(-(value + 1)) + 1;
    } else {
        num = (unsigned int)value;
    }

    do {
        unsigned int rem = num % base;
        *ptr++ = (rem > 9) ? (rem - 10) + 'a' : rem + '0';
        num /= base;
    } while (num != 0);

    *ptr-- = '\0';

    while (low < ptr) {
        char tmp = *low;
        *low++ = *ptr;
        *ptr-- = tmp;
    }

    return str;
}

double constrain(double x, double min, double max){
    if (x < min){
        return min;
    }
    if (x > max){
        return max;
    }
    return x;
}

double abs(double x){
    return x < 0.0 ? -x : x;
}

double pow_int(double base, int exp) {
    double result = 1.0;

    if (exp < 0) {
        base = 1.0 / base;
        exp = -exp;
    }

    while (exp > 0) {
        result *= base;
        exp--;
    }

    return result;
}

struct Fuel fuel_get(double dt, double waterMass, double controlDepth, double neutronFlux, double temperatureFuel, double coreFlow){
    double SigmaF235 = N235 * U235_Fission * BARN;
    double SigmaC235 = N235 * U235_Capture * BARN;
    double SigmaC238 = N238 * U238_Capture * BARN;

    double SigmaAFuel = SigmaF235 + SigmaC235 + SigmaC238;

    double v = 2.43;
    double eta = (v * SigmaF235) / SigmaAFuel;

    double U = SigmaAFuel;
    double M = C12_Capture * BARN * N235;

    double insertion = 1 - controlDepth;
    double CR = (B10_Capture * BARN * NB10) * insertion;

    double f = U / (U + M + CR);

    double voids = neutronFlux / FullPowerFlux;
    double totalCoreFlow = constrain(abs(coreFlow-1),0,1);
    voids = constrain(totalCoreFlow*voids,0,0.7);

    f = f*(1-voids);

    double p = 0.9;
    double eps = 1.03;
    double Pfn1 = 0.97;
    double Ptn1 = 0.97;

    double alpha = 0.0001;
    char Tref = 20;

    double kEff = eta * f * p * eps * Pfn1 * Ptn1;
    kEff *= (1 - alpha * (temperatureFuel - Tref));
    double kStep = pow_int(kEff, dt * 5);

    return (struct Fuel){kStep, kEff};
}

static int rod_x(const char* key){
    return (key[0] - '0') * 10 + (key[1] - '0');
}

static int rod_y(const char* key){
    return (key[3] - '0') * 10 + (key[4] - '0');
}

static int rod_find(int x, int y){
    for (int i = 0; i < ROD_COUNT; i++){
        if (rod_x(rods[i].key) == x && rod_y(rods[i].key) == y){
            return i;
        }
    }
    return -1;
}

static double pow_m02(double v){
    double r = 1.0;
    while (r*r*r*r*r < v){
        r *= 2.0;
    }
    for (int i = 0; i < 40; i++){
        double r4 = r*r*r*r;
        r = r - (r4*r - v) / (5.0*r4);
    }
    return 1.0 / r;
}

void reactor_physics(double dt){
  double totalCoreFlow = RRCAPercent + RRCBPercent;

  double produced_n[DEF_ROD_COUNT]; //index = rod, value = neutron flux
  double k_factors[DEF_ROD_COUNT];  //index = rod, value = kStep

  double avg_power = 0;
  double old_temp = reactorWaterTemperature;
  double new_temp = reactorWaterTemperature;
  for (int i = 0; i < ROD_COUNT; i++){
    struct RodState info = rods[i].value;
    double NeutronFlux = info.n; if (NeutronFlux < 100){NeutronFlux = 100;}
    struct Fuel mykEffArgs = fuel_get(dt, waterMass, (double)info.p/48, NeutronFlux, reactorWaterTemperature, totalCoreFlow);

    k_factors[i] = mykEffArgs.kStep;
    produced_n[i] = info.n * mykEffArgs.kStep; if (produced_n[i] < 10){produced_n[i] = 10;}

    double energy = info.n/FullPowerFlux;
    avg_power += energy;
    energy = energy*760; //*delta # in MWt

    double calories = (energy*1000000)/ROD_COUNT;
    double HeatC = calories/1000;

    double TempNow = (HeatC/waterMass)*dt;
    new_temp += TempNow;
  }

  avg_power /= ROD_COUNT;

  double diffusion_deltas[DEF_ROD_COUNT];
  for (int i = 0; i < ROD_COUNT; i++){
    diffusion_deltas[i] = 0;
  }

  for (int i = 0; i < ROD_COUNT; i++){
    int x = rod_x(rods[i].key);
    int y = rod_y(rods[i].key);
    double my_amount = produced_n[i];

    for (int d = 0; d < 4; d++){
      int nx = x + directions[d].x;
      int ny = y + directions[d].y;
      int n = rod_find(nx, ny);

      if (n >= 0){
        double neighbor_amount = produced_n[n];
        double transport_rate = k_factors[i];
        double transported = (my_amount - neighbor_amount) / 10 * transport_rate * dt;

        diffusion_deltas[i] -= transported;
        diffusion_deltas[n] += transported;
      }else{
        double transport_rate = k_factors[i];

        double lost_flux = my_amount * 0.94;
        double transported = (my_amount - lost_flux)/10 * transport_rate;

        diffusion_deltas[i] -= transported;
      }
    }
  }
  for (int i = 0; i < ROD_COUNT; i++){
    double diff = diffusion_deltas[i] / 2;
    double final = produced_n[i] + diff; if (final < 10){final = 10;}

    rods[i].value.n = final;
  }

  // static so they survive between calls (locals reset every tick)
  static double time_since_sd = 0;
  static double power_before_sd = 0;

  if (avg_power < 0.02){
    if (time_since_sd == 0){
      power_before_sd = avg_power;
    }
    time_since_sd += dt;
  }else{
    power_before_sd = 0;
    time_since_sd = 0;
  }
  double pw = power_before_sd;
  double t_0 = 100*86400;
  double t = time_since_sd+1;

  double decay = 0.0622 * pw * (pow_m02(t) - pow_m02(t_0 + t));
  decay *= 1.3;

  double heat_generated = decay*760;
  double calories = heat_generated*1000000;

  double HeatC = calories/1000;

  double TempNow = (HeatC/waterMass * 4.18)*dt;
  new_temp += TempNow;

  const int boilTemp = 110; //so much for the core being slightly pressurized smh
  if (reactorWaterTemperature > boilTemp){
    double excess = reactorWaterTemperature - boilTemp;

    double steam_generated = excess * 1;
    reactorWaterTemperature -= steam_generated * 0.01;
  }

  reactorWaterTemperature += new_temp - old_temp;
}

bool reactor_init(ProgramArgs args){
    print("", "\n\nLemion Industries Boiling Water Reactor Simulator\nVersion 0.1\n(C) Lemion Industries 2026\n\nInitializing...\n\n", 0x0F, 0x0F);
    
    print("ROD COUNT: ", itoa(ROD_COUNT, strbuf, 10), 0x0F, 0x0F);
    print("", "\n\n", 0x0F, 0x0F);
    print("CROSS SECTIONS: ", "", 0x0F, 0x0F);
    print("", "\n", 0x0F, 0x0F);
    print("  U235_CAPTURE: ", itoa(U235_Capture, strbuf, 10), 0x0F, 0x0F);
    print("", "\n", 0x0F, 0x0F);
    print("  U235_FISSION: ", itoa(U235_Fission, strbuf, 10), 0x0F, 0x0F);
    print("", "\n", 0x0F, 0x0F);
    print("  U238_CAPTURE: ", itoa(U238_Capture, strbuf, 10), 0x0F, 0x0F);
    print("", "\n", 0x0F, 0x0F);
    print("  H2_SCATTER: ", itoa(H2_Scatter, strbuf, 10), 0x0F, 0x0F);
    print("", "\n", 0x0F, 0x0F);
    print("  C12_CAPTURE: ", itoa(C12_Capture, strbuf, 10), 0x0F, 0x0F);
    print("", "\n", 0x0F, 0x0F);
    print("  B10_CAPTURE: ", itoa(B10_Capture, strbuf, 10), 0x0F, 0x0F);
    print("", "\n\n", 0x0F, 0x0F);

    while (x < 50000000){ // 3 seconds at 2.8 GHz, hopefully standard enough
        x++;
    }
    x = 0;

    set_cursor(0, 0);
    
    for (int i = 0; i < TEXT_H; i++){
        print("", "                                                                                ", 0x0F, 0x0F);
    }

    return true;
}

void zeroindex(const char *instr, char *outbuf) {
    if (instr[0] != '\0' && instr[1] == '\0') {
        char c = instr[0];
        outbuf[0] = '0';
        outbuf[1] = c;
        outbuf[2] = '\0';
    } else {
        int i = 0;
        while (instr[i] != '\0') {
            outbuf[i] = instr[i];
            i++;
        }
        outbuf[i] = '\0';
    }
}

static int key_equals(const char* a, const char* b){
    for (int i = 0; i < 5; i++){
        if (a[i] != b[i]){
            return 0;
        }
    }
    return 1;
}

void render_fcd(){
    int startX = 13;
    int startY = 2;
    int cellWidth = 7;

    for (int i = 0; i < ROD_COUNT; i++) {
        int col = (rod_x(rods[i].key) - 3) / 6;
        int row = (rod_y(rods[i].key) - 3) / 6;

        int x = startX + col * cellWidth;
        int y = startY + row * 2;

        if (i == selectedRod){
            set_cursor(x, y);
            print("", rods[i].key, 0x0F, 0x0F);
        }
        else{
            set_cursor(x, y);
            print("", rods[i].key, 0x07, 0x07);
        }
        if (rods[i].value.p == 0){
            set_cursor(x+ 1, y + 1);
            zeroindex(itoa(rods[i].value.p, strbuf, 10), strbuf);
            print("", strbuf, 0x02, 0x02);
        }
        else if (rods[i].value.p == 48){
            set_cursor(x+ 1, y + 1);
            zeroindex(itoa(rods[i].value.p, strbuf, 10), strbuf);
            print("", strbuf, 0x04, 0x04);
        }
        else{
            set_cursor(x+ 1, y + 1);
            zeroindex(itoa(rods[i].value.p, strbuf, 10), strbuf);
            print("", strbuf, 0x06, 0x06);
        }
    }
}

void rod_update(){
    if (secs == 0){
        for (int i = 0; i < ROD_COUNT; i++){
            if (rods[i].value.state == WITHDRAW && rods[i].value.p < 48){
                rods[i].value.p++;
            }
            else if (rods[i].value.state == INSERT && rods[i].value.p > 0){
                rods[i].value.p--;
            }
            rods[i].value.state = IDLE;
        }
    }
}

void handle_scram(){
    if (!scrammed){
        return;
    }
    for (int i = 0; i < ROD_COUNT; i++){
        rods[i].value.state = INSERT;
    }
}

void render_gauges(){
    set_cursor(1, 18);
    double totalNeutrons = 0;
    for (int i = 0; i < ROD_COUNT; i++){
        totalNeutrons = totalNeutrons + rods[i].value.n;
    }
    const double APRM = totalNeutrons / FullPowerFlux;
    ftoa(APRM, strbuf, 2);
    print("APRM % RATED: ", strbuf, 0x0F, 0x0F);
    print("", "      ", 0x0F, 0x0F);
    ftoa(reactorWaterTemperature, strbuf, 2);
    print("TEMP DEG C: ", strbuf, 0x0F, 0x0F);
}

void reactor_update(void){
    const double dt = 0.20;
    while (x < 250000){ // 25 milliseconds at 2.8 GHz, hopefully standard enough
        x++;
    }
    x = 0;
    secs++;
    annsecs++;
    if (secs > 5){
        secs = 0;
    }
    if (annsecs > 50){
        annsecs = 0;
    }
    set_cursor(0, 0);
    if (scrammed){
        print("", "RPS TRIP", 0x07, annsecs < 25 ? 0x07 : 0x04);
    }
    else {
        print("", "RPS TRIP", 0x0F,0x07);
    }
    handle_scram();
    rod_update();
    render_fcd();
    render_gauges();
    reactor_physics(dt);

    print("\n\n\nCONTROLS:\n", "LEFTARROW, RIGHTARROW: ROD SELECTION\nUPARROW, DOWNARROW: ROD MOTION OVERRIDE\nBACKSPACE: INITIATE/RESET REACTOR SCRAM", 0x0F, 0x0F);
}

void reactor_input(KeyEvent ch){
    switch (ch.code){
        case KEY_RIGHT:
            if (selectedRod < ROD_COUNT - 1){
                selectedRod++;
            }
            break;
        case KEY_LEFT:
            if (selectedRod > 0){
                selectedRod--;
            }
            break;
        case KEY_UP:
            rods[selectedRod].value.state = WITHDRAW;
            break;
        case KEY_DOWN:
            rods[selectedRod].value.state = INSERT;
            break;
        case KEY_BACKSPACE:
            scrammed = !scrammed;
    }
}