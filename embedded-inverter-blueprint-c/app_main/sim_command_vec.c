/**
 * @file sim_command_vec.c
 * @brief sim_inv への指令をベクトル制御に反映する（sim_command_vec.h を参照）
 */
#include "sim_command_vec.h"

void sim_command_apply_vec(const SimCommand *cmd, VecAppContext *app, SimVecInverter *pmsm)
{
    switch (cmd->kind) {
    case SIM_CMD_RUN:
        vec_app_start(app, (float)cmd->value);
        break;
    case SIM_CMD_STOP:
        vec_app_stop(app);
        break;
    case SIM_CMD_RESET:
        vec_app_reset_fault(app);
        break;
    case SIM_CMD_TORQUE:
        sim_vec_inverter_set_load_torque(pmsm, (float)cmd->value);
        break;
    case SIM_CMD_LOAD: /* 仮想 PMSM に負荷抵抗はない */
    case SIM_CMD_QUIT:
    case SIM_CMD_DEBUG: /* 返事を出すので、呼び出し側で扱う */
    default:
        break;
    }
}
