.. _deck-session(1):

============
deck-session
============

-------------------------------
Session startup script for deck
-------------------------------

SYNOPSIS
--------
|   **deck-session** [OPTIONS...]


DESCRIPTION
-----------

``deck-session`` is the script to startup deck including required
components like the Wayland compositor ``keel`` and an on screen
keyboard like ``rudder`` or ``squeekboard``. The script is rarely invoked by a
user but rather activated by a display manager or systemd unit. However to
diagnose session startup and debugging it is perfectly valid to e.g. log into
a tty and invoke ``deck-session`` to bring up deck and needed components.
Note that your session might then lack environment variables set by the
display manager so behavior can differ.

OPTIONS
-------

``-h``, ``--help``
   Print help and exit

``--version``
   Print version and exit

CONFIGURATION FILES
-------------------
The session script looks at the following configuration files:

- ``/usr/share/deck/keel.ini``: Configuration passed to the compositor (fallback: ``phoc.ini``)
- ``/etc/deck/keel.ini``: Used instead of the above if present (fallback: ``/etc/phosh/phoc.ini``)

ENVIRONMENT VARIABLES
---------------------

``deck-session`` honors the following environment variables:

- ``WLR_BACKENDS``: The backends the wlroots library should use when keel launches. See
  https://gitlab.freedesktop.org/wlroots/wlroots/-/blob/master/docs/env_vars.md

For debugging purposes you can put environment variables into
``~/.deckdebug`` (or legacy ``~/.phoshdebug``) which is read at session startup.

See also
--------

``deck(1)`` ``keel(1)`` ``keel.ini(5)`` ``rudder(1)``
