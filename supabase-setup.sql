-- Jalankan sekali di Supabase Dashboard > SQL Editor.
create table if not exists public.irrigation_config (
  id integer primary key check (id = 1),
  config jsonb not null,
  updated_at timestamptz not null default now()
);

-- Akses tabel dilakukan hanya oleh API server menggunakan service_role key.
-- Jangan menambahkan service_role key ke variabel NEXT_PUBLIC_* atau kode browser.
alter table public.irrigation_config enable row level security;
