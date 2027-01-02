# press.sh CODE [ms]: a button on the built-in pad
e=/dev/input/event3; sendevent $e 1 $1 1; sendevent $e 0 0 0; sleep ${2:-0.08}; sendevent $e 1 $1 0; sendevent $e 0 0 0
