-- Volts RP account database
-- SQLite schema for open.mp (database file belongs in the server's scriptfiles directory).
-- Execute PRAGMA foreign_keys = ON for every opened connection.

PRAGMA foreign_keys = ON;

CREATE TABLE IF NOT EXISTS contas (
    id            INTEGER PRIMARY KEY AUTOINCREMENT,
    usuario       TEXT NOT NULL COLLATE NOCASE UNIQUE,
    senha_hash    TEXT NOT NULL,
    email         TEXT NOT NULL COLLATE NOCASE,
    status        TEXT NOT NULL DEFAULT 'ativo',
    criada_em     TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP,
    ultimo_login  TEXT
);

CREATE TABLE IF NOT EXISTS personagens (
    id             INTEGER PRIMARY KEY AUTOINCREMENT,
    conta_id       INTEGER NOT NULL,
    nome           TEXT NOT NULL COLLATE NOCASE UNIQUE,
    skin           INTEGER NOT NULL DEFAULT 0,
    dinheiro       INTEGER NOT NULL DEFAULT 0,
    nivel          INTEGER NOT NULL DEFAULT 1,
    experiencia    INTEGER NOT NULL DEFAULT 0,
    criado_em      TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP,
    atualizado_em  TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP,
    CONSTRAINT fk_personagens_conta
        FOREIGN KEY (conta_id) REFERENCES contas(id)
        ON DELETE CASCADE
);

-- Intentionally no foreign key to contas: audit rows must survive account deletion.
-- conta_id keeps the original numeric account ID for historical reference.
CREATE TABLE IF NOT EXISTS logs_contas (
    id          INTEGER PRIMARY KEY AUTOINCREMENT,
    conta_id    INTEGER NOT NULL,
    evento      TEXT NOT NULL,
    descricao   TEXT NOT NULL DEFAULT '',
    criado_em   TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP
);

CREATE INDEX IF NOT EXISTS idx_personagens_conta_id
    ON personagens(conta_id);

CREATE INDEX IF NOT EXISTS idx_logs_conta_id_criado_em
    ON logs_contas(conta_id, criado_em);
