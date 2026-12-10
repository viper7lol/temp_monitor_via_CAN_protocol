################################################################################
# Automatically-generated file. Do not edit!
################################################################################

# Add inputs and outputs from these tool invocations to the build variables 
C_SRCS += \
../src/DHT11.c \
../src/Temp_monitor.c \
../src/can_bus.c \
../src/clock.c \
../src/led.c \
../src/main.c \
../src/timer_us.c \
../src/uart.c 

OBJS += \
./src/DHT11.o \
./src/Temp_monitor.o \
./src/can_bus.o \
./src/clock.o \
./src/led.o \
./src/main.o \
./src/timer_us.o \
./src/uart.o 

C_DEPS += \
./src/DHT11.d \
./src/Temp_monitor.d \
./src/can_bus.d \
./src/clock.d \
./src/led.d \
./src/main.d \
./src/timer_us.d \
./src/uart.d 


# Each subdirectory must supply rules for building sources it contributes
src/%.o: ../src/%.c
	@echo 'Building file: $<'
	@echo 'Invoking: Standard S32DS C Compiler'
	arm-none-eabi-gcc "@src/DHT11.args" -MMD -MP -MF"$(@:%.o=%.d)" -MT"$(@)" -o "$@" "$<"
	@echo 'Finished building: $<'
	@echo ' '


