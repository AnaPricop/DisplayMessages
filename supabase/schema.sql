-- =====================================================================
--  Display Messages - Supabase schema
--  Run the whole file in Supabase: SQL Editor -> New query -> Run.
--  Safe to run again after updates (it never deletes your data).
-- =====================================================================

-- ---------- Screens (the ESP32 boards) ----------
create table if not exists public.screens (
  id          uuid primary key default gen_random_uuid(),
  owner       uuid not null default auth.uid() references auth.users(id) on delete cascade,
  name        text not null default 'My screen' check (length(trim(name)) > 0),
  device_key  text not null unique default replace(gen_random_uuid()::text, '-', ''),
  last_seen   timestamptz,
  created_at  timestamptz not null default now()
);

-- wallpaper, quick phrases, quiet hours, volume (edited from the app, read by the screen)
alter table public.screens add column if not exists settings jsonb not null default '{}'::jsonb;

-- ---------- Messages ----------
-- direction: to_screen = phone -> screen, from_screen = screen -> phone
-- kind: text | drawing | voice | reaction
--   drawing payload: {"s":[{"c":"#rrggbb","w":4,"p":[x,y,x,y,...]}]}  (320x240 space)
--   voice payload:   {"url":"<signed url>","path":"<storage path>","ms":12345}
--   reaction body:   heart | star | smile | hug | sun | moon
create table if not exists public.screen_messages (
  id            bigint generated always as identity primary key,
  screen_id     uuid not null references public.screens(id) on delete cascade,
  direction     text not null check (direction in ('to_screen', 'from_screen')),
  kind          text not null default 'text' check (kind in ('text', 'drawing', 'voice', 'reaction')),
  body          text check (body is null or length(body) <= 1000),
  payload       jsonb,
  audio_path    text,
  created_at    timestamptz not null default now(),
  delivered_at  timestamptz,
  read_at       timestamptz,
  check (kind <> 'text' or length(trim(coalesce(body, ''))) > 0)
);
create index if not exists screen_messages_screen_id on public.screen_messages (screen_id, id);

do $$ begin
  alter table public.screen_messages add constraint screen_messages_payload_size
    check (payload is null or octet_length(payload::text) <= 120000);
exception when duplicate_object then null; end $$;

-- ---------- App access (only the owner of a screen) ----------
alter table public.screens         enable row level security;
alter table public.screen_messages enable row level security;

-- old policy names from the first version
drop policy if exists "screens: proprietar"          on public.screens;
drop policy if exists "messages: citire proprietar"  on public.screen_messages;
drop policy if exists "messages: trimitere"          on public.screen_messages;
drop policy if exists "messages: actualizare"        on public.screen_messages;
drop policy if exists "messages: stergere"           on public.screen_messages;

drop policy if exists "screens: owner"         on public.screens;
drop policy if exists "messages: owner read"   on public.screen_messages;
drop policy if exists "messages: owner send"   on public.screen_messages;
drop policy if exists "messages: owner update" on public.screen_messages;
drop policy if exists "messages: owner delete" on public.screen_messages;

create policy "screens: owner" on public.screens
  for all to authenticated
  using (owner = auth.uid()) with check (owner = auth.uid());

create policy "messages: owner read" on public.screen_messages
  for select to authenticated
  using (exists (select 1 from public.screens s where s.id = screen_id and s.owner = auth.uid()));

-- the app can only send towards the screen
create policy "messages: owner send" on public.screen_messages
  for insert to authenticated
  with check (direction = 'to_screen'
              and exists (select 1 from public.screens s where s.id = screen_id and s.owner = auth.uid()));

-- the app marks messages from the screen as seen
create policy "messages: owner update" on public.screen_messages
  for update to authenticated
  using (exists (select 1 from public.screens s where s.id = screen_id and s.owner = auth.uid()))
  with check (exists (select 1 from public.screens s where s.id = screen_id and s.owner = auth.uid()));

create policy "messages: owner delete" on public.screen_messages
  for delete to authenticated
  using (exists (select 1 from public.screens s where s.id = screen_id and s.owner = auth.uid()));

-- ---------- Helpers ----------

-- Finds the screen for a device key (raises if the key is wrong)
create or replace function public._screen_by_key(p_key text)
returns public.screens
language plpgsql security definer set search_path = public as $$
declare s public.screens;
begin
  select * into s from public.screens where device_key = p_key;
  if not found then
    raise exception 'unknown device key' using errcode = '28000';
  end if;
  return s;
end $$;
revoke all on function public._screen_by_key(text) from public, anon, authenticated;

-- Drawing JSON -> short text the ESP32 can read without much memory:
--   "rrggbb,w,x,y,x,y;rrggbb,w,x,y,..."
create or replace function public._drawing_compact(p jsonb)
returns text
language sql immutable as $$
  select coalesce(string_agg(
           concat(ltrim(coalesce(st->>'c', '#ffffff'), '#'), ',', coalesce(st->>'w', '4'), ',',
                  (select string_agg(round((v #>> '{}')::numeric)::text, ',' order by i)
                     from jsonb_array_elements(st->'p') with ordinality a(v, i))),
           ';' order by si), '')
  from jsonb_array_elements(coalesce(p->'s', '[]'::jsonb)) with ordinality b(st, si)
$$;

-- ---------- Functions called by the screen (with its key, no account) ----------

-- old function from the first version
drop function if exists public.screen_pull(text, bigint);

-- Every few seconds: settings + new unread messages (marks them delivered)
create or replace function public.screen_sync(p_key text, p_after bigint default 0)
returns jsonb
language plpgsql security definer set search_path = public as $$
declare
  s public.screens;
  msgs jsonb;
  unread integer;
begin
  s := public._screen_by_key(p_key);
  update public.screens set last_seen = now() where id = s.id;

  with sel as (
    select m.id, m.kind, m.body, m.created_at
    from public.screen_messages m
    where m.screen_id = s.id and m.direction = 'to_screen'
      and m.read_at is null and m.id > coalesce(p_after, 0)
    order by m.id
    limit 10
  ), upd as (
    update public.screen_messages u
       set delivered_at = coalesce(u.delivered_at, now())
      from sel where u.id = sel.id
    returning u.id
  )
  select coalesce(jsonb_agg(jsonb_build_object(
           'id', sel.id, 'kind', sel.kind, 'body', left(coalesce(sel.body, ''), 300),
           'at', sel.created_at) order by sel.id), '[]'::jsonb)
    into msgs
  from sel;

  select count(*) into unread from public.screen_messages
   where screen_id = s.id and direction = 'to_screen' and read_at is null;

  return jsonb_build_object('name', s.name, 'settings', s.settings,
                            'unread', unread, 'new', msgs);
end $$;

-- The message list on the screen (both directions, newest first)
create or replace function public.screen_history(p_key text, p_before bigint default null, p_limit integer default 20)
returns jsonb
language plpgsql security definer set search_path = public as $$
declare
  s public.screens;
  res jsonb;
begin
  s := public._screen_by_key(p_key);
  select coalesce(jsonb_agg(jsonb_build_object(
           'id', m.id,
           'out', m.direction = 'from_screen',
           'kind', m.kind,
           'body', left(coalesce(m.body, ''), 80),
           'at', m.created_at,
           'read', m.read_at is not null) order by m.id desc), '[]'::jsonb)
    into res
  from (select * from public.screen_messages
         where screen_id = s.id and (p_before is null or id < p_before)
         order by id desc
         limit least(greatest(coalesce(p_limit, 20), 1), 40)) m;
  return res;
end $$;

-- One full message (text, voice link, drawing size)
create or replace function public.screen_get(p_key text, p_id bigint)
returns jsonb
language plpgsql security definer set search_path = public as $$
declare
  s public.screens;
  m public.screen_messages;
begin
  s := public._screen_by_key(p_key);
  select * into m from public.screen_messages where screen_id = s.id and id = p_id;
  if not found then return null; end if;
  return jsonb_build_object(
    'id', m.id,
    'out', m.direction = 'from_screen',
    'kind', m.kind,
    'body', coalesce(m.body, ''),
    'at', m.created_at,
    'points', case when m.kind = 'drawing'
                   then (select coalesce(sum(jsonb_array_length(st->'p')) / 2, 0)
                           from jsonb_array_elements(coalesce(m.payload->'s', '[]'::jsonb)) st) end,
    'audio', case when m.kind = 'voice' then m.payload->>'url' end,
    'ms', case when m.kind = 'voice' then (m.payload->>'ms')::integer end);
end $$;

-- A drawing as short text, streamed by the screen straight into its memory
create or replace function public.screen_drawing(p_key text, p_id bigint)
returns text
language plpgsql security definer set search_path = public as $$
declare
  s public.screens;
  d text;
begin
  s := public._screen_by_key(p_key);
  select public._drawing_compact(payload) into d
    from public.screen_messages where screen_id = s.id and id = p_id and kind = 'drawing';
  return coalesce(d, '');
end $$;

-- The screen says a message was read
create or replace function public.screen_mark_read(p_key text, p_id bigint)
returns boolean
language plpgsql security definer set search_path = public as $$
declare
  s public.screens;
  n integer;
begin
  s := public._screen_by_key(p_key);
  update public.screen_messages
     set read_at = coalesce(read_at, now()),
         delivered_at = coalesce(delivered_at, now())
   where screen_id = s.id and id = p_id and direction = 'to_screen';
  get diagnostics n = row_count;
  return n > 0;
end $$;

-- The screen sends something to the phone: a drawing, a reaction or a quick phrase
create or replace function public.screen_send(p_key text, p_kind text, p_body text default null, p_payload jsonb default null)
returns bigint
language plpgsql security definer set search_path = public as $$
declare
  s public.screens;
  new_id bigint;
begin
  s := public._screen_by_key(p_key);
  if p_kind not in ('text', 'drawing', 'reaction') then
    raise exception 'the screen cannot send %', p_kind using errcode = '22023';
  end if;
  insert into public.screen_messages (screen_id, direction, kind, body, payload)
  values (s.id, 'from_screen', p_kind, nullif(trim(coalesce(p_body, '')), ''), p_payload)
  returning id into new_id;
  update public.screens set last_seen = now() where id = s.id;
  return new_id;
end $$;

revoke all on function public.screen_sync(text, bigint)             from public;
revoke all on function public.screen_history(text, bigint, integer) from public;
revoke all on function public.screen_get(text, bigint)              from public;
revoke all on function public.screen_drawing(text, bigint)          from public;
revoke all on function public.screen_mark_read(text, bigint)        from public;
revoke all on function public.screen_send(text, text, text, jsonb)  from public;
grant execute on function public.screen_sync(text, bigint)             to anon, authenticated;
grant execute on function public.screen_history(text, bigint, integer) to anon, authenticated;
grant execute on function public.screen_get(text, bigint)              to anon, authenticated;
grant execute on function public.screen_drawing(text, bigint)          to anon, authenticated;
grant execute on function public.screen_mark_read(text, bigint)        to anon, authenticated;
grant execute on function public.screen_send(text, text, text, jsonb)  to anon, authenticated;

-- ---------- Voice notes: private storage bucket ----------
-- Files live at voice/<screen id>/<file>.wav. Only the owner can upload or read them;
-- the screen plays them through a long-lived signed link the app saves in the message.
do $$
begin
  if exists (select 1 from information_schema.schemata where schema_name = 'storage') then
    insert into storage.buckets (id, name, public, file_size_limit, allowed_mime_types)
    values ('voice', 'voice', false, 5242880, array['audio/wav'])
    on conflict (id) do nothing;

    execute 'drop policy if exists "voice: owner upload" on storage.objects';
    execute 'drop policy if exists "voice: owner read" on storage.objects';
    execute 'drop policy if exists "voice: owner delete" on storage.objects';
    execute $p$create policy "voice: owner upload" on storage.objects for insert to authenticated
      with check (bucket_id = 'voice' and exists (select 1 from public.screens s
                  where s.owner = auth.uid() and s.id::text = (storage.foldername(objects.name))[1]))$p$;
    execute $p$create policy "voice: owner read" on storage.objects for select to authenticated
      using (bucket_id = 'voice' and exists (select 1 from public.screens s
             where s.owner = auth.uid() and s.id::text = (storage.foldername(objects.name))[1]))$p$;
    execute $p$create policy "voice: owner delete" on storage.objects for delete to authenticated
      using (bucket_id = 'voice' and exists (select 1 from public.screens s
             where s.owner = auth.uid() and s.id::text = (storage.foldername(objects.name))[1]))$p$;
  end if;
end $$;

-- ---------- Realtime: the app sees "delivered" / "seen" and new screen messages at once ----------
do $$
begin
  if exists (select 1 from pg_publication where pubname = 'supabase_realtime')
     and not exists (select 1 from pg_publication_tables
                     where pubname = 'supabase_realtime' and tablename = 'screen_messages') then
    alter publication supabase_realtime add table public.screen_messages;
  end if;
  if exists (select 1 from pg_publication where pubname = 'supabase_realtime')
     and not exists (select 1 from pg_publication_tables
                     where pubname = 'supabase_realtime' and tablename = 'screens') then
    alter publication supabase_realtime add table public.screens;
  end if;
end $$;
