/* Go online with MiamiDX, with retries. ISONLINE returns RC 1 = online */
port = 'MIAMI.1'
do i = 1 to 60 while ~show('P', port)
  address command 'C:Wait 1'
end
if ~show('P', port) then do
  say 'MiamiDX did not start (no ARexx port after 60 s)'
  exit 0
end
say 'MiamiDX running after' i 's'
address command 'C:Wait 2'
do try = 1 to 5
  if online() then leave
  say 'Try' try': ONLINEGUI ppp0'
  address value port
  'ONLINEGUI ppp0'
  say '  rc' rc
  do 15 while ~online()
    address command 'C:Wait 1'
  end
end
if online() then say 'ONLINE' time()
else say 'NOT ONLINE after 5 tries - is the modem plugged in?'
exit 0
online:
  address value 'MIAMI.1'
  'ISONLINE'
  return rc = 1
