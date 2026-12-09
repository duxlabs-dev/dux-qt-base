#!/usr/bin/env ruby
require "fiddle"

%w[INT TERM].each { |name| Signal.trap(name, "SYSTEM_DEFAULT") }

lib = Fiddle.dlopen("libdux-qt-base.so.0")
dqb_main = Fiddle::Function.new(lib["dqb_main"], [Fiddle::TYPE_INT, Fiddle::TYPE_VOIDP], Fiddle::TYPE_INT)

args = [$PROGRAM_NAME, *ARGV].map { |arg| Fiddle::Pointer[arg] }
argv = [*args.map(&:to_i), 0].pack("J*")
exit dqb_main.call(args.size, argv)
