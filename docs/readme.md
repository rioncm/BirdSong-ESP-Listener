# BirdSongEar

## Overview

This project aims to create small remote microphones to capture audio and send it to an instance of BirdSong Analyzer for processing. 

# Current Version

## V1

## Version Goals
Create a functional remote microphone which records and posts to a local network end point for processing. 

- functions
    - wifi setup via web interface
    - settings web interface 
    - health endpoint
- settings
    - /BirdSong/ BirdSong URL
    - recording
        - Record Length
        - Record Frequency (how often)
        - recording settings for tuning
            - ??
    - host Name for mDNS and part of posts
    - api key for posting 
    - location name
    - lat
    - long

# knowns
- V1 will be usb powered continously 
- see hardware.md for hardware informaiton

## Building

- Use `pio run -e esp32dev -t upload` for classic ESP32 DevKitC builds.
- Use `pio run -e esp32c3 -t upload` for the Seeed Studio XIAO ESP32C3 (requires the wiring listed in `docs/hardware.md`).


# Future Versions
This section is included to help with development decision making in for the current version. This is not intended to be part of the current development stage. 

- solar powered
- remote network via cell or other technology
