 # ECE 5 Project: Mini DJ Controller

## Overview

This project proposes a compact audio player that plays WAV files from a memory card and outputs them to a speaker. A potentiometer controls volume. A motorized scratch knob uses a BLDC motor and magnetic encoder to track knob velocity and provide audio scratch feedback, inspired by the open-source [Smart Knob project](https://share.google/uAUdkYv02XkkdCNGm) as well as [Pudphones Rotation Station](https://www.instagram.com/pudphones/reel/DgRfJIatgal/)

The enclosure is CADed using AI assisted CAD tool Zoo Design, dimentions are below: [CAD Files](./dj-controller-casing)

## Features

- Play WAV audio from a memory card.
- Buffer samples read from the SD card, then streamed to the onboard DAC.
- Adjust volume with a potentiometer.
- Scratch or control playback using the motorized knob.
- Play audio through a speaker.

## [Processing and improvements](#processing-and-improvements)

- Run the motor-control loop on one of the Fruit Jam's two cores.
- Uses the SimpleFoc Arduino Library to drive the motor, and enable feedback control with the AS5600 magnetic sensor
- Use the second core for audio streaming and real-time display updates, coordinating the work with interrupts as needed.
- Audio driven by built-in TLV320DAC3100 I2S DAC on the Adafruit Fruitjam
- display uses [U8G2 display driver Library](https://github.com/olikraus/u8g2)
- Buffering SD-card samples before DAC output can help keep audio playback continuous while other tasks run.

Bluetooth streaming using built in esp-32 wifi module are possible future extensions.
Further controls can include joystick modeul to control playback speed.

## Parts and references

- Battery: two 18650 lithium-ion cells
- Controller: Adafruit Fruit Jam 
- Motor driver: [SimpleFOCMini](https://www.makerfabs.com/simplefocmini.html)
- BLDC motor: [DFRobot FIT1034 listing](https://www.mouser.com/en/ProductDetail/DFRobot/FIT1034?qs=6avfeC6zeS69VWqeg1y5gQ%3D%3D&mgh=1&srsltid=AYCX9vIoY9fSsu9hGvZC2BdVraxLIqlqGwW6lcVtmkDdK-TybEXPhrXBmEk)
- Motor documentation: [DFRobot FIT1034 Wiki](https://wiki.dfrobot.com/fit1034/) 

## Open questions

- Design appropriate charging and protection for the two lithium-ion cells.
- Decide whether Bluetooth streaming is in scope.
