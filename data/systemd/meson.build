gsd_wants = ''
foreach component : gsd_required_components
  gsd_wants += 'Wants=' + component + '.target\n'
endforeach

session_dropins = ['gnome-session@deck.target.d']

sessionconf = configuration_data()
sessionconf.set('gsd_wants', gsd_wants)
sessionconf.set('app_id', app_id)

foreach session_dropin : session_dropins
  configure_file(
    input: 'deck.session.conf.in',
    output: 'session.conf',
    install_dir: systemduserdir / session_dropin,
    configuration: sessionconf,
    install: true,
  )
endforeach

serviceconf = configuration_data()
serviceconf.set('libexecdir', libexecdir)
serviceconf.set('unlocked_arg', get_option('unlocked') ? ' --unlocked' : '')
configure_file(
  input: 'deck.service.in',
  output: 'deck.service',
  install_dir: systemduserdir,
  configuration: serviceconf,
  install: true,
)

calserviceconf = configuration_data()
calserviceconf.set('app_id', app_id)
calserviceconf.set('shell', meson.project_name())
calserviceconf.set('libexecdir', libexecdir)
configure_file(
  input: 'CalendarServer.service.in',
  output: app_id + '.CalendarServer.service',
  install_dir: systemduserdir,
  configuration: calserviceconf,
  install: true,
)

install_data('deck.target', 'mobi.phosh.OSK.target', install_dir: systemduserdir)
install_symlink(
  'mobi.phosh.Shell.service',
  install_dir: systemduserdir,
  pointing_to: 'deck.service',
)
install_symlink(
  'mobi.phosh.Shell.target',
  install_dir: systemduserdir,
  pointing_to: 'deck.target',
)
