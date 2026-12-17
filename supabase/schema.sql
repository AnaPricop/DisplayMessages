-- =====================================================================
--  Ecranul de mesaje - schema Supabase
--  Ruleaza tot fisierul in Supabase: SQL Editor -> New query -> Run.
--  Se poate rula de mai multe ori (nu sterge nimic).
-- =====================================================================

-- ---------- Ecranele (placile ESP32) ----------
create table if not exists public.screens (
  id          uuid primary key default gen_random_uuid(),
  owner       uuid not null default auth.uid() references auth.users(id) on delete cascade,
  name        text not null default 'Ecranul' check (length(trim(name)) > 0),
  device_key  text not null unique default replace(gen_random_uuid()::text, '-', ''),
  last_seen   timestamptz,
  created_at  timestamptz not null default now()
);

-- ---------- Mesajele ----------
-- direction: to_screen = de pe telefon spre ecran, from_screen = de pe ecran spre telefon
-- kind: text acum; drawing, voice, reaction in etapele urmatoare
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

-- ---------- Acces din aplicatie (doar proprietarul ecranului) ----------
alter table public.screens         enable row level security;
alter table public.screen_messages enable row level security;

drop policy if exists "screens: proprietar"          on public.screens;
drop policy if exists "messages: citire proprietar"  on public.screen_messages;
drop policy if exists "messages: trimitere"          on public.screen_messages;
drop policy if exists "messages: actualizare"        on public.screen_messages;
drop policy if exists "messages: stergere"           on public.screen_messages;

create policy "screens: proprietar" on public.screens
  for all to authenticated
  using (owner = auth.uid()) with check (owner = auth.uid());

create policy "messages: citire proprietar" on public.screen_messages
  for select to authenticated
  using (exists (select 1 from public.screens s where s.id = screen_id and s.owner = auth.uid()));

-- din aplicatie se trimite doar spre ecran
create policy "messages: trimitere" on public.screen_messages
  for insert to authenticated
  with check (direction = 'to_screen'
              and exists (select 1 from public.screens s where s.id = screen_id and s.owner = auth.uid()));

-- (pentru mai tarziu: aplicatia marcheaza ca citite mesajele venite de la ecran)
create policy "messages: actualizare" on public.screen_messages
  for update to authenticated
  using (exists (select 1 from public.screens s where s.id = screen_id and s.owner = auth.uid()))
  with check (exists (select 1 from public.screens s where s.id = screen_id and s.owner = auth.uid()));

create policy "messages: stergere" on public.screen_messages
  for delete to authenticated
  using (exists (select 1 from public.screens s where s.id = screen_id and s.owner = auth.uid()));

-- ---------- Functiile apelate de ecran (cu cheia lui, fara cont) ----------

-- Ecranul cere mesajele necitite cu id mai mare decat ultimul primit.
-- Le marcheaza "ajunse" (delivered_at) si actualizeaza last_seen.
create or replace function public.screen_pull(p_key text, p_after bigint default 0)
returns table (id bigint, kind text, body text, payload jsonb, audio_path text, created_at timestamptz)
language plpgsql security definer set search_path = public as $$
#variable_conflict use_column
declare
  s public.screens;
begin
  select * into s from public.screens where device_key = p_key;
  if not found then
    raise exception 'cheie necunoscuta' using errcode = '28000';
  end if;

  update public.screens set last_seen = now() where public.screens.id = s.id;

  return query
  with sel as (
    select m.* from public.screen_messages m
    where m.screen_id = s.id
      and m.direction = 'to_screen'
      and m.read_at is null
      and m.id > coalesce(p_after, 0)
    order by m.id
    limit 10
  ), upd as (
    update public.screen_messages u
       set delivered_at = coalesce(u.delivered_at, now())
      from sel where u.id = sel.id
    returning u.id
  )
  select sel.id, sel.kind, sel.body, sel.payload, sel.audio_path, sel.created_at
  from sel order by sel.id;
end $$;

-- Ecranul spune ca un mesaj a fost citit
create or replace function public.screen_mark_read(p_key text, p_id bigint)
returns boolean
language plpgsql security definer set search_path = public as $$
declare
  s public.screens;
  n integer;
begin
  select * into s from public.screens where device_key = p_key;
  if not found then
    raise exception 'cheie necunoscuta' using errcode = '28000';
  end if;

  update public.screen_messages
     set read_at = coalesce(read_at, now()),
         delivered_at = coalesce(delivered_at, now())
   where screen_id = s.id and id = p_id and direction = 'to_screen';
  get diagnostics n = row_count;
  return n > 0;
end $$;

revoke all on function public.screen_pull(text, bigint)      from public;
revoke all on function public.screen_mark_read(text, bigint) from public;
grant execute on function public.screen_pull(text, bigint)      to anon, authenticated;
grant execute on function public.screen_mark_read(text, bigint) to anon, authenticated;

-- ---------- Realtime: aplicatia vede imediat "a ajuns" / "vazut" ----------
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
