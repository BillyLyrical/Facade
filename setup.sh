#!/bin/sh
# masque-setup — create $MASQUE_HOME directory structure and default config

set -e

MASQUE_HOME="${MASQUE_HOME:-$HOME/.masque}"

echo "setting up $MASQUE_HOME"

mkdir -p "$MASQUE_HOME"/{sock,db,log,lib,blueprints}

# Only write config if it doesn't already exist
if [ ! -f "$MASQUE_HOME/config" ]; then
	cat > "$MASQUE_HOME/config" <<EOF
[broker]
listen = unix://$MASQUE_HOME/sock/masqued.sock
face_listen = unix://$MASQUE_HOME/sock/face.sock
db_path = $MASQUE_HOME/db/masque.db
blueprint_dir = $MASQUE_HOME/blueprints

[prefs]
admin =

[facade]
default =
font = /usr/share/fonts/truetype/dejavu/DejaVuSans.ttf
font_size = 14
bg = #FFF8E8
surface = #FFFDF0
text = #8B5A00
text_dim = #A08050
border = #DAA520
accent = #B8860B
hover = #FFF0B4
pressed = #DAA520
sep = #DAA520
EOF
	echo "created $MASQUE_HOME/config"
else
	echo "$MASQUE_HOME/config already exists, skipping"
fi

echo "done"
