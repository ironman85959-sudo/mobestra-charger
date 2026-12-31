// tools/make_models.py ne banaya; haath se mat badlo
#pragma once
const int PROPS_AT = 19;
const int L_IDLE_AT = 30, L_IDLE_N = 1;
const int L_RUN_AT = 31, L_RUN_N = 8;
const int L_SIT_AT = 39, L_SIT_N = 1;
const int L_SNEAK_AT = 40, L_SNEAK_N = 6;
const int L_JUMP_AT = 46, L_JUMP_N = 1;
const int U_AIM_AT = 47, U_AIM_N = 1;
const int U_SHOOT_AT = 48, U_SHOOT_N = 2;
const int U_RELOAD_AT = 50, U_RELOAD_N = 6;
const int F_PICK_AT = 56, F_PICK_N = 5;
const int F_DEATH_AT = 61, F_DEATH_N = 8;
const int LOW_AT = 30, UP_AT = 47;
const float PELVIS[17][3] = {{0.005f, 0.905f, -0.079f}, {0.019f, 0.856f, -0.049f}, {0.007f, 0.742f, -0.049f}, {-0.008f, 0.923f, -0.049f}, {-0.016f, 0.963f, -0.049f}, {-0.017f, 0.856f, -0.049f}, {-0.005f, 0.742f, -0.049f}, {0.007f, 0.923f, -0.049f}, {0.016f, 0.963f, -0.049f}, {0.032f, 0.499f, -0.271f}, {0.029f, 0.500f, -0.272f}, {0.038f, 0.547f, -0.271f}, {0.023f, 0.544f, -0.267f}, {0.000f, 0.494f, -0.266f}, {-0.009f, 0.544f, -0.268f}, {0.006f, 0.546f, -0.269f}, {-0.029f, 0.896f, -0.082f}};
const float HAND[9][3] = {{-0.193f, 0.517f, 0.500f}, {-0.195f, 0.530f, 0.450f}, {-0.194f, 0.532f, 0.468f}, {-0.193f, 0.517f, 0.500f}, {-0.281f, 0.557f, 0.352f}, {-0.310f, 0.558f, 0.304f}, {-0.351f, 0.586f, 0.303f}, {-0.296f, 0.563f, 0.364f}, {-0.193f, 0.517f, 0.500f}};
