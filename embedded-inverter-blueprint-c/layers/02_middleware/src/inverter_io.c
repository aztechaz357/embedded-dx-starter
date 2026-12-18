/**
 * @file inverter_io.c
 * @brief [Middleware 層] インバータの入出力の実装
 */
#include "inverter_io.h"

#include "hal_inverter.h"

void inverter_io_init(InverterIo *io, const struct HalInverter *hal)
{
    io->hal = hal;
}

InverterInput inverter_io_measure(const InverterIo *io)
{
    InverterInput in;

    in.current_a = io->hal->read_current_a(io->hal->ctx);
    in.hw_tripped = io->hal->poll_hw_trip(io->hal->ctx);
    return in;
}

void inverter_io_output(const InverterIo *io, float voltage_v, float freq_hz)
{
    io->hal->set_pwm_voltage(io->hal->ctx, voltage_v, freq_hz);
}

void inverter_io_shutdown(const InverterIo *io)
{
    io->hal->gate_shutdown(io->hal->ctx);
}

void vec_inverter_io_init(VecInverterIo *io, const struct HalVectorInverter *hal)
{
    io->hal = hal;
}

VecInverterInput vec_inverter_io_measure(const VecInverterIo *io)
{
    VecInverterInput in;

    io->hal->read_phase_currents(io->hal->ctx, &in.current_a.u, &in.current_a.v, &in.current_a.w);
    in.mech_angle_rad = io->hal->read_rotor_angle_rad(io->hal->ctx);
    in.hw_tripped = io->hal->poll_hw_trip(io->hal->ctx);
    return in;
}

void vec_inverter_io_output(const VecInverterIo *io, const VecAbc *voltage_v)
{
    io->hal->set_phase_voltages(io->hal->ctx, voltage_v->u, voltage_v->v, voltage_v->w);
}

void vec_inverter_io_shutdown(const VecInverterIo *io)
{
    io->hal->gate_shutdown(io->hal->ctx);
}
