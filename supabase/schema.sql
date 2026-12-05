-- ModDeck online backend (Supabase / Postgres).
-- Paste this whole file into Supabase -> SQL Editor -> New query -> Run. It is safe to run again.
--
-- Security model: the app ships with the public (publishable/anon) key, so every rule lives here,
-- enforced by row-level security:
--   * anyone can read mod statuses and the owner's public profile (shown as "Mod by")
--   * signed-in users can create reports and read only their own
--   * only profiles with role = 'owner' can change mod statuses and manage reports
--   * nobody can change their own role from the app
-- SECURITY DEFINER helpers live in the `private` schema, which the REST API does not expose.

-- ---------------------------------------------------------------- private helpers schema
create schema if not exists private;
revoke all on schema private from public;
grant usage on schema private to authenticated;

-- ---------------------------------------------------------------- profiles
create table if not exists public.profiles (
  id           uuid primary key references auth.users (id) on delete cascade,
  discord_id   text,
  username     text,
  display_name text,
  avatar_url   text,
  role         text not null default 'user' check (role in ('user', 'owner')),
  created_at   timestamptz not null default now(),
  updated_at   timestamptz not null default now()
);

-- Copies the Discord name/avatar into profiles on sign-up and on every later login.
create or replace function private.handle_auth_user()
returns trigger
language plpgsql
security definer
set search_path = ''
as $$
declare
  meta jsonb := coalesce(new.raw_user_meta_data, '{}'::jsonb);
begin
  insert into public.profiles (id, discord_id, username, display_name, avatar_url)
  values (
    new.id,
    meta ->> 'provider_id',
    -- Discord's new usernames arrive as "name#0"; keep real legacy tags like "name#1234".
    coalesce(nullif(regexp_replace(meta ->> 'name', '#0$', ''), ''), meta ->> 'full_name', meta ->> 'user_name'),
    coalesce(meta -> 'custom_claims' ->> 'global_name', meta ->> 'full_name', meta ->> 'name'),
    meta ->> 'avatar_url'
  )
  on conflict (id) do update set
    discord_id   = excluded.discord_id,
    username     = excluded.username,
    display_name = excluded.display_name,
    avatar_url   = excluded.avatar_url,
    updated_at   = now();
  return new;
end;
$$;

drop trigger if exists on_auth_user_changed on auth.users;
create trigger on_auth_user_changed
  after insert or update of raw_user_meta_data on auth.users
  for each row execute function private.handle_auth_user();

-- True when the signed-in user is the owner. SECURITY DEFINER so policies can call it without recursion.
create or replace function private.is_owner()
returns boolean
language sql
stable
security definer
set search_path = ''
as $$
  select exists (select 1 from public.profiles where id = (select auth.uid()) and role = 'owner');
$$;

alter table public.profiles enable row level security;

-- Old policy names from earlier versions of this file.
drop policy if exists "profiles: read own" on public.profiles;
drop policy if exists "profiles: owner reads all" on public.profiles;
drop policy if exists "profiles: anyone reads the owner" on public.profiles;

drop policy if exists "profiles: anon reads the owner" on public.profiles;
create policy "profiles: anon reads the owner" on public.profiles
  for select to anon using (role = 'owner');

drop policy if exists "profiles: signed-in read" on public.profiles;
create policy "profiles: signed-in read" on public.profiles
  for select to authenticated
  using (id = (select auth.uid()) or role = 'owner' or (select private.is_owner()));
-- No insert/update/delete policies: profiles are only written by the trigger above,
-- so nobody can promote themselves to owner from the app.

-- ---------------------------------------------------------------- mods
create table if not exists public.mods (
  id              text primary key,
  game_app_id     bigint,
  name            text not null,
  status          text not null default 'testing' check (status in ('working', 'testing', 'updating', 'broken')),
  supported_build text,
  mod_version     text,
  notes           text check (char_length(notes) <= 500),
  updated_at      timestamptz not null default now()
);

alter table public.mods enable row level security;

drop policy if exists "mods: anyone reads" on public.mods;
create policy "mods: anyone reads" on public.mods
  for select to anon, authenticated using (true);

drop policy if exists "mods: owner inserts" on public.mods;
create policy "mods: owner inserts" on public.mods
  for insert to authenticated with check (private.is_owner());

drop policy if exists "mods: owner updates" on public.mods;
create policy "mods: owner updates" on public.mods
  for update to authenticated using (private.is_owner()) with check (private.is_owner());

drop policy if exists "mods: owner deletes" on public.mods;
create policy "mods: owner deletes" on public.mods
  for delete to authenticated using (private.is_owner());

-- ---------------------------------------------------------------- reports
create table if not exists public.reports (
  id             bigint generated always as identity primary key,
  mod_id         text not null references public.mods (id) on delete cascade,
  user_id        uuid not null default auth.uid() references public.profiles (id) on delete cascade,
  game_build     text check (char_length(game_build) <= 40),
  mod_version    text check (char_length(mod_version) <= 40),
  loader_version text check (char_length(loader_version) <= 40),
  category       text not null check (category in ('wont_load', 'crash', 'feature_broken', 'other')),
  feature        text check (char_length(feature) <= 120),
  message        text not null check (char_length(message) between 3 and 2000),
  status         text not null default 'open' check (status in ('open', 'investigating', 'fixed', 'wont_fix')),
  owner_note     text check (char_length(owner_note) <= 1000),
  created_at     timestamptz not null default now(),
  updated_at     timestamptz not null default now()
);

create index if not exists reports_status_idx on public.reports (status, created_at desc);
create index if not exists reports_user_idx on public.reports (user_id, created_at desc);
create index if not exists reports_mod_idx on public.reports (mod_id);

alter table public.reports enable row level security;

drop policy if exists "reports: users create their own" on public.reports;
create policy "reports: users create their own" on public.reports
  for insert to authenticated
  with check (user_id = (select auth.uid()) and status = 'open' and owner_note is null);

drop policy if exists "reports: read own, owner reads all" on public.reports;
create policy "reports: read own, owner reads all" on public.reports
  for select to authenticated
  using (user_id = (select auth.uid()) or private.is_owner());

drop policy if exists "reports: owner updates" on public.reports;
create policy "reports: owner updates" on public.reports
  for update to authenticated using (private.is_owner()) with check (private.is_owner());

drop policy if exists "reports: owner deletes" on public.reports;
create policy "reports: owner deletes" on public.reports
  for delete to authenticated using (private.is_owner());

-- Spam guard: at most 5 reports per user per 10 minutes.
create or replace function private.reports_rate_limit()
returns trigger
language plpgsql
security definer
set search_path = ''
as $$
begin
  if (select count(*) from public.reports
      where user_id = new.user_id and created_at > now() - interval '10 minutes') >= 5 then
    raise exception 'You are sending reports too quickly. Please wait a few minutes.';
  end if;
  return new;
end;
$$;

drop trigger if exists reports_rate_limit on public.reports;
create trigger reports_rate_limit
  before insert on public.reports
  for each row execute function private.reports_rate_limit();

-- ---------------------------------------------------------------- updated_at
create or replace function public.touch_updated_at()
returns trigger
language plpgsql
set search_path = ''
as $$
begin
  new.updated_at := now();
  return new;
end;
$$;

drop trigger if exists mods_touch on public.mods;
create trigger mods_touch before update on public.mods
  for each row execute function public.touch_updated_at();

drop trigger if exists reports_touch on public.reports;
create trigger reports_touch before update on public.reports
  for each row execute function public.touch_updated_at();

-- ---------------------------------------------------------------- mod requests (one row per Steam game)
-- Anyone can see the list; signed-in users request games and vote; only the owner sets status/notes.
create table if not exists public.mod_requests (
  app_id     bigint primary key check (app_id > 0 and app_id < 100000000),
  name       text not null check (char_length(name) between 1 and 200),
  status     text not null default 'open' check (status in ('open', 'planned', 'in_progress', 'added', 'declined')),
  owner_note text check (char_length(owner_note) <= 500),
  votes      integer not null default 0,
  created_by uuid default auth.uid() references public.profiles (id) on delete set null,
  created_at timestamptz not null default now(),
  updated_at timestamptz not null default now()
);
create index if not exists mod_requests_rank_idx on public.mod_requests (votes desc, created_at desc);
create index if not exists mod_requests_created_by_idx on public.mod_requests (created_by);

alter table public.mod_requests enable row level security;

drop policy if exists "mod_requests: anyone reads" on public.mod_requests;
create policy "mod_requests: anyone reads" on public.mod_requests
  for select to anon, authenticated using (true);

drop policy if exists "mod_requests: users create" on public.mod_requests;
create policy "mod_requests: users create" on public.mod_requests
  for insert to authenticated
  with check (created_by = (select auth.uid()) and status = 'open' and owner_note is null and votes = 0);

drop policy if exists "mod_requests: owner updates" on public.mod_requests;
create policy "mod_requests: owner updates" on public.mod_requests
  for update to authenticated using (private.is_owner()) with check (private.is_owner());

drop policy if exists "mod_requests: owner deletes" on public.mod_requests;
create policy "mod_requests: owner deletes" on public.mod_requests
  for delete to authenticated using (private.is_owner());

-- Votes ("I want this too"). Messages are private to the voter and the owner.
create table if not exists public.mod_request_votes (
  app_id     bigint not null references public.mod_requests (app_id) on delete cascade,
  user_id    uuid not null default auth.uid() references public.profiles (id) on delete cascade,
  message    text check (char_length(message) <= 500),
  created_at timestamptz not null default now(),
  primary key (app_id, user_id)
);
create index if not exists mod_request_votes_user_idx on public.mod_request_votes (user_id);

alter table public.mod_request_votes enable row level security;

drop policy if exists "mod_request_votes: read own, owner reads all" on public.mod_request_votes;
create policy "mod_request_votes: read own, owner reads all" on public.mod_request_votes
  for select to authenticated using (user_id = (select auth.uid()) or private.is_owner());

drop policy if exists "mod_request_votes: users vote" on public.mod_request_votes;
create policy "mod_request_votes: users vote" on public.mod_request_votes
  for insert to authenticated with check (user_id = (select auth.uid()));

drop policy if exists "mod_request_votes: remove own, owner removes any" on public.mod_request_votes;
create policy "mod_request_votes: remove own, owner removes any" on public.mod_request_votes
  for delete to authenticated using (user_id = (select auth.uid()) or private.is_owner());

-- Keeps mod_requests.votes in step; users can't write that column themselves.
create or replace function private.mod_request_vote_count()
returns trigger
language plpgsql
security definer
set search_path = ''
as $$
begin
  if tg_op = 'INSERT' then
    update public.mod_requests set votes = votes + 1 where app_id = new.app_id;
  else
    update public.mod_requests set votes = greatest(votes - 1, 0) where app_id = old.app_id;
  end if;
  return null;
end;
$$;

drop trigger if exists mod_request_votes_count on public.mod_request_votes;
create trigger mod_request_votes_count
  after insert or delete on public.mod_request_votes
  for each row execute function private.mod_request_vote_count();

-- Spam guard: 5 new games and 15 votes per user per 10 minutes.
create or replace function private.mod_requests_rate_limit()
returns trigger
language plpgsql
security definer
set search_path = ''
as $$
begin
  if tg_table_name = 'mod_requests' then
    if (select count(*) from public.mod_requests
        where created_by = new.created_by and created_at > now() - interval '10 minutes') >= 5 then
      raise exception 'You are requesting games too quickly. Please wait a few minutes.';
    end if;
  elsif (select count(*) from public.mod_request_votes
         where user_id = new.user_id and created_at > now() - interval '10 minutes') >= 15 then
    raise exception 'You are voting too quickly. Please wait a few minutes.';
  end if;
  return new;
end;
$$;

drop trigger if exists mod_requests_rate_limit on public.mod_requests;
create trigger mod_requests_rate_limit
  before insert on public.mod_requests
  for each row execute function private.mod_requests_rate_limit();

drop trigger if exists mod_request_votes_rate_limit on public.mod_request_votes;
create trigger mod_request_votes_rate_limit
  before insert on public.mod_request_votes
  for each row execute function private.mod_requests_rate_limit();

drop trigger if exists mod_requests_touch on public.mod_requests;
create trigger mod_requests_touch before update on public.mod_requests
  for each row execute function public.touch_updated_at();

-- ---------------------------------------------------------------- bug reports about ModDeck itself
create table if not exists public.app_reports (
  id          bigint generated always as identity primary key,
  user_id     uuid not null default auth.uid() references public.profiles (id) on delete cascade,
  category    text not null check (category in ('bug', 'crash', 'scan', 'login', 'visual', 'idea')),
  message     text not null check (char_length(message) between 3 and 2000),
  app_version text check (char_length(app_version) <= 40),
  os_version  text check (char_length(os_version) <= 80),
  screen      text check (char_length(screen) <= 120),
  status      text not null default 'open' check (status in ('open', 'investigating', 'fixed', 'wont_fix')),
  owner_note  text check (char_length(owner_note) <= 1000),
  created_at  timestamptz not null default now(),
  updated_at  timestamptz not null default now()
);
create index if not exists app_reports_status_idx on public.app_reports (status, created_at desc);
create index if not exists app_reports_user_idx on public.app_reports (user_id, created_at desc);

alter table public.app_reports enable row level security;

drop policy if exists "app_reports: users create their own" on public.app_reports;
create policy "app_reports: users create their own" on public.app_reports
  for insert to authenticated
  with check (user_id = (select auth.uid()) and status = 'open' and owner_note is null);

drop policy if exists "app_reports: read own, owner reads all" on public.app_reports;
create policy "app_reports: read own, owner reads all" on public.app_reports
  for select to authenticated using (user_id = (select auth.uid()) or private.is_owner());

drop policy if exists "app_reports: owner updates" on public.app_reports;
create policy "app_reports: owner updates" on public.app_reports
  for update to authenticated using (private.is_owner()) with check (private.is_owner());

drop policy if exists "app_reports: owner deletes" on public.app_reports;
create policy "app_reports: owner deletes" on public.app_reports
  for delete to authenticated using (private.is_owner());

create or replace function private.app_reports_rate_limit()
returns trigger
language plpgsql
security definer
set search_path = ''
as $$
begin
  if (select count(*) from public.app_reports
      where user_id = new.user_id and created_at > now() - interval '10 minutes') >= 5 then
    raise exception 'You are sending reports too quickly. Please wait a few minutes.';
  end if;
  return new;
end;
$$;

drop trigger if exists app_reports_rate_limit on public.app_reports;
create trigger app_reports_rate_limit
  before insert on public.app_reports
  for each row execute function private.app_reports_rate_limit();

drop trigger if exists app_reports_touch on public.app_reports;
create trigger app_reports_touch before update on public.app_reports
  for each row execute function public.touch_updated_at();

-- ---------------------------------------------------------------- remote mod releases
-- Mod files are GitHub release assets of DoctorL1n/ModDeck-mods. A row holds the release record that
-- scripts/publish-mod.cjs signs on the owner's PC: `record` is JSON text, `signature` an Ed25519
-- signature over its UTF-8 bytes. The app trusts only the signature (it carries the public keys);
-- the trigger copies the other columns from the record, for queries and checks.
-- Players see published and revoked releases. Revoked = never load, not even a downloaded copy.
create table if not exists public.mod_releases (
  id           bigint generated always as identity primary key,
  mod_id       text not null references public.mods(id) on delete restrict,
  version      text not null check (version ~ '^\d{1,4}\.\d{1,4}\.\d{1,4}$'),
  record       text not null check (char_length(record) <= 200000),
  signature    text not null check (signature ~ '^[A-Za-z0-9+/]{86}==$'),
  file_url     text not null check (file_url ~ '^https://github\.com/DoctorL1n/ModDeck-mods/releases/download/[A-Za-z0-9._-]+/[A-Za-z0-9._-]+$'),
  file_size    integer not null check (file_size between 1 and 52428800),
  sha256       text not null check (sha256 ~ '^[0-9a-f]{64}$'),
  is_published boolean not null default false,
  revoked      boolean not null default false,
  created_at   timestamptz not null default now(),
  published_at timestamptz,
  unique (mod_id, version)
);

-- Fills the columns from the record on insert; after that only is_published and revoked may change.
create or replace function private.mod_release_guard()
returns trigger
language plpgsql
set search_path = ''
as $$
declare
  r jsonb;
begin
  if tg_op = 'INSERT' then
    begin
      r := new.record::jsonb;
    exception when others then
      raise exception 'The release record is not valid JSON.';
    end;
    new.mod_id    := r->>'modId';
    new.version   := r->>'version';
    new.file_url  := r->'file'->>'url';
    new.file_size := (r->'file'->>'size')::integer;
    new.sha256    := r->'file'->>'sha256';
  elsif new.record is distinct from old.record or new.signature is distinct from old.signature
     or new.mod_id is distinct from old.mod_id or new.version is distinct from old.version
     or new.file_url is distinct from old.file_url or new.file_size is distinct from old.file_size
     or new.sha256 is distinct from old.sha256 or new.created_at is distinct from old.created_at then
    raise exception 'A release can''t be changed once it is added. Publish a new version instead.';
  end if;
  if new.is_published and new.published_at is null then
    new.published_at := now();
  end if;
  return new;
end;
$$;

drop trigger if exists mod_release_guard on public.mod_releases;
create trigger mod_release_guard before insert or update on public.mod_releases
  for each row execute function private.mod_release_guard();

alter table public.mod_releases enable row level security;

drop policy if exists "mod_releases: anon reads published" on public.mod_releases;
create policy "mod_releases: anon reads published" on public.mod_releases
  for select to anon using (is_published or revoked);

drop policy if exists "mod_releases: signed-in read" on public.mod_releases;
create policy "mod_releases: signed-in read" on public.mod_releases
  for select to authenticated using (is_published or revoked or (select private.is_owner()));

drop policy if exists "mod_releases: owner inserts" on public.mod_releases;
create policy "mod_releases: owner inserts" on public.mod_releases
  for insert to authenticated with check ((select private.is_owner()));

drop policy if exists "mod_releases: owner updates" on public.mod_releases;
create policy "mod_releases: owner updates" on public.mod_releases
  for update to authenticated using ((select private.is_owner())) with check ((select private.is_owner()));

drop policy if exists "mod_releases: owner deletes" on public.mod_releases;
create policy "mod_releases: owner deletes" on public.mod_releases
  for delete to authenticated using ((select private.is_owner()));

-- ---------------------------------------------------------------- changelog entries
-- News shown in the app's News panel. mod_id null = news about ModDeck itself.
-- changes: [{"type": "new" | "updated" | "fixed", "text": "..."}]
create table if not exists public.changelog_entries (
  id           bigint generated always as identity primary key,
  mod_id       text references public.mods(id) on delete set null,
  version      text check (char_length(version) <= 20),
  title        text not null check (char_length(title) between 1 and 120),
  summary      text check (char_length(summary) <= 1000),
  changes      jsonb not null default '[]'::jsonb,
  is_published boolean not null default false,
  published_at timestamptz,
  created_at   timestamptz not null default now(),
  updated_at   timestamptz not null default now()
);

create index if not exists changelog_entries_mod_id_idx on public.changelog_entries (mod_id);

create or replace function private.changelog_entry_guard()
returns trigger
language plpgsql
set search_path = ''
as $$
begin
  if jsonb_typeof(new.changes) <> 'array' or jsonb_array_length(new.changes) > 50 or exists (
    select 1 from jsonb_array_elements(new.changes) c
    where jsonb_typeof(c) <> 'object'
       or coalesce(c->>'type', '') not in ('new', 'updated', 'fixed')
       or char_length(coalesce(c->>'text', '')) not between 1 and 300
  ) then
    raise exception 'Each change needs a type (new, updated or fixed) and 1 to 300 characters of text, 50 changes at most.';
  end if;
  if new.is_published and new.published_at is null then
    new.published_at := now();
  end if;
  new.updated_at := now();
  return new;
end;
$$;

drop trigger if exists changelog_entry_guard on public.changelog_entries;
create trigger changelog_entry_guard before insert or update on public.changelog_entries
  for each row execute function private.changelog_entry_guard();

alter table public.changelog_entries enable row level security;

drop policy if exists "changelog_entries: anon reads published" on public.changelog_entries;
create policy "changelog_entries: anon reads published" on public.changelog_entries
  for select to anon using (is_published);

drop policy if exists "changelog_entries: signed-in read" on public.changelog_entries;
create policy "changelog_entries: signed-in read" on public.changelog_entries
  for select to authenticated using (is_published or (select private.is_owner()));

drop policy if exists "changelog_entries: owner inserts" on public.changelog_entries;
create policy "changelog_entries: owner inserts" on public.changelog_entries
  for insert to authenticated with check ((select private.is_owner()));

drop policy if exists "changelog_entries: owner updates" on public.changelog_entries;
create policy "changelog_entries: owner updates" on public.changelog_entries
  for update to authenticated using ((select private.is_owner())) with check ((select private.is_owner()));

drop policy if exists "changelog_entries: owner deletes" on public.changelog_entries;
create policy "changelog_entries: owner deletes" on public.changelog_entries
  for delete to authenticated using ((select private.is_owner()));

-- ---------------------------------------------------------------- catalog revision
-- One row. Bumped on every change to releases or changelog entries, so the app checks one number
-- and only downloads the catalog when it changed. Nobody writes it directly.
create table if not exists public.catalog_state (
  id         smallint primary key default 1 check (id = 1),
  revision   bigint not null default 0,
  updated_at timestamptz not null default now()
);
insert into public.catalog_state (id) values (1) on conflict (id) do nothing;

alter table public.catalog_state enable row level security;

drop policy if exists "catalog_state: anyone reads" on public.catalog_state;
create policy "catalog_state: anyone reads" on public.catalog_state
  for select to anon, authenticated using (true);

-- SECURITY DEFINER: the owner has no write policy on catalog_state.
create or replace function private.bump_catalog_revision()
returns trigger
language plpgsql
security definer
set search_path = ''
as $$
begin
  update public.catalog_state set revision = revision + 1, updated_at = now() where id = 1;
  return null;
end;
$$;

drop trigger if exists bump_catalog_revision on public.mod_releases;
create trigger bump_catalog_revision after insert or update or delete on public.mod_releases
  for each row execute function private.bump_catalog_revision();

drop trigger if exists bump_catalog_revision on public.changelog_entries;
create trigger bump_catalog_revision after insert or update or delete on public.changelog_entries
  for each row execute function private.bump_catalog_revision();

-- ---------------------------------------------------------------- function permissions
-- is_owner(): only policies for signed-in users call it. Trigger functions need no grants to fire.
revoke execute on function private.is_owner() from public, anon;
grant execute on function private.is_owner() to authenticated;
revoke execute on function private.handle_auth_user() from public, anon, authenticated;
revoke execute on function private.reports_rate_limit() from public, anon, authenticated;
revoke execute on function public.touch_updated_at() from public, anon, authenticated;
revoke execute on function private.mod_request_vote_count() from public, anon, authenticated;
revoke execute on function private.mod_requests_rate_limit() from public, anon, authenticated;
revoke execute on function private.app_reports_rate_limit() from public, anon, authenticated;
revoke execute on function private.mod_release_guard() from public, anon, authenticated;
revoke execute on function private.changelog_entry_guard() from public, anon, authenticated;
revoke execute on function private.bump_catalog_revision() from public, anon, authenticated;

-- ---------------------------------------------------------------- realtime
-- Lets the app update mod statuses and the owner panel live.
do $$
begin
  if not exists (select 1 from pg_publication_tables where pubname = 'supabase_realtime' and tablename = 'mods') then
    alter publication supabase_realtime add table public.mods;
  end if;
  if not exists (select 1 from pg_publication_tables where pubname = 'supabase_realtime' and tablename = 'reports') then
    alter publication supabase_realtime add table public.reports;
  end if;
  if not exists (select 1 from pg_publication_tables where pubname = 'supabase_realtime' and tablename = 'mod_requests') then
    alter publication supabase_realtime add table public.mod_requests;
  end if;
  if not exists (select 1 from pg_publication_tables where pubname = 'supabase_realtime' and tablename = 'app_reports') then
    alter publication supabase_realtime add table public.app_reports;
  end if;
end;
$$;

-- ---------------------------------------------------------------- seed
insert into public.mods (id, game_app_id, name, status, supported_build, mod_version)
values ('in-heat', 1962890, 'IN HEAT Mod Menu', 'testing', '25989072', '0.1.0')
on conflict (id) do nothing;
