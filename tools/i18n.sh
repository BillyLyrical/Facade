#!/bin/sh
# i18n.sh — polyglot wrapper for i18n management
#   i18n.sh index              generate 00INDEX from [about] sections
#   i18n.sh zip [out]          create .i18nz archive (default: i18n/facade-i18n.i18nz)
#   i18n.sh list               list available translations from 00INDEX
#   i18n.sh import [file|dir]  import .i18n files into database
#   i18n.sh import-all         import all 68 bundled translations

REPO="${REPO:-$(cd "$(dirname "$0")/.." && pwd)}"
POLYGLOT="$REPO/facade/src/polyglot/polyglot"

if [ ! -f "$POLYGLOT" ]; then
	echo "polyglot not built — run: make -C facade/src/polyglot"
	exit 1
fi

I18N_DIR="$REPO/i18n"

case "$1" in
	index)
		cd "$I18N_DIR" && "$POLYGLOT" index
		;;
	zip)
		cd "$I18N_DIR" && "$POLYGLOT" zip ${2:+--out "$2"}
		;;
	list)
		cd "$I18N_DIR" && "$POLYGLOT" list
		;;
	import)
		if [ -n "$2" ]; then
			if [ -d "$2" ]; then
				cd "$I18N_DIR" && "$POLYGLOT" import --dir "$2"
			elif [ -f "$2" ]; then
				cd "$I18N_DIR" && "$POLYGLOT" import --file "$2"
			else
				echo "not found: $2"
				exit 1
			fi
		else
			cd "$I18N_DIR" && "$POLYGLOT" import
		fi
		;;
	import-all)
		cd "$I18N_DIR" && "$POLYGLOT" import --dir .
		;;
	*)
		echo "usage: i18n.sh [index|zip|list|import|import-all] [arg]"
		echo ""
		echo "commands:"
		echo "  index       generate 00INDEX from [about] sections in .i18n files"
		echo "  zip [out]   create .i18nz archive for distribution"
		echo "  list        show available translations with titles"
		echo "  import [f]  import a .i18n file or directory into the database"
		echo "  import-all  import all bundled translations"
		;;
esac
