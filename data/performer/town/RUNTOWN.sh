#!/bin/sh
#
# Run perfly with the performer town database
#
/usr/sbin/perfly -F /usr/share/Performer/data/town -N -L -E tag -l 2 -d -p 2500,2500,2 -g 2 -3 $* town_ogl_pfi.pfb

