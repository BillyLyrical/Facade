# Only one server can bind() to a given path at a time
# if the sessonid is unit32 it's unguessable.
# MASQUED has 2 UDS Sockets BIND & FACE
 
user starts masqued...
   MASQUED bind(~/.masque/sock/masqued.sock)

app starts - given MASQUED Socket (arg or default)...
   BIND -> MASQUED : hello(App path/name, Blueprint name/string/path )
   ## MASQUED -> BIND : OK get ready(Session id)

if FACE not spawned yet...
   MASQUED spawns FACE : init( Session id, MASQUED Socket )
   FACE -> MASQUED : ok_ready( Session id, FACE Socket)

new surface...
   MASQUED -> FACE new_surface(Session id, Surface_id, Widget opcode tree )
   FACE -> MASQUED ok_listening( session_id, surface_id)

   MASQUED -> BIND : Ok (Surface id, FACE Socket )
   BIND -> FACE (Surface id, vars etc)










