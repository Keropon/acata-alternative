# acata-alternative

This project is still a work in progress and will not work, so it is not ready for usage yet!  

## Overview

This module replaces the functionality of `acata`/`acatahd` module, allowing loading of CDVD and HDD data from alternative devices.  

## Usage

Inject the module into an IOPRP image on the dongle which the game loads (modifying `IOPBTCONF` if needed), ensuring that the module is loaded before the original `acata`/`acatahd` module.  

## License

This project is licensed under the AFLv2 license. Please read the `LICENSE` file for more information.  
