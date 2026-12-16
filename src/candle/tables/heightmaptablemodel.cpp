// This file is a part of "Candle" application.
// Copyright 2015-2021 Hayrullin Denis Ravilevich

#include "heightmaptablemodel.h"

#include <QtMath>

HeightMapTableModel::HeightMapTableModel(QObject *parent) : QAbstractTableModel(parent)
{
    m_data.append(QVector<double>());
}

void HeightMapTableModel::resize(int cols, int rows)
{
    beginResetModel();

    m_data.clear();
    for (int i = 0; i < rows; i++) {
        QVector<double> row;
        row.reserve(cols);
        for (int j = 0; j < cols; j++)
            row.append(qQNaN());
        m_data.append(row);
    }

    endResetModel();
}

QVariant HeightMapTableModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.column() < 0)
        return QVariant();

    if (index.row() >= m_data.count() || m_data.isEmpty() ||
        index.column() >= m_data[index.row()].count())
        return QVariant();

    if (role == Qt::DisplayRole || role == Qt::EditRole) {
        const double value = m_data[index.row()][index.column()];
        return qIsNaN(value) ? QString("--") : QString::number(value, 'f', 2);
    }

    if (role == Qt::UserRole) {
        return m_data[index.row()][index.column()];
    }

    if (role == Qt::TextAlignmentRole) {
        return Qt::AlignCenter;
    }

    return QVariant();
}

bool HeightMapTableModel::setData(const QModelIndex &index, const QVariant &value, int role)
{
    if (!index.isValid() || index.row() < 0 || index.column() < 0 ||
        index.row() >= m_data.count() ||
        index.column() >= m_data[index.row()].count())
        return false;

    m_data[index.row()][index.column()] = value.toDouble();

    // DisplayRole reads the same stored value, including when the height-map
    // scanner writes it through UserRole. Notify QTableView for every cell.
    emit dataChanged(index, index);

    if (role == Qt::EditRole)
        emit dataChangedByUserInput();

    return true;
}

bool HeightMapTableModel::insertRow(int row, const QModelIndex &parent)
{
    Q_UNUSED(parent)

    m_data.insert(row, QVector<double>());
    return true;
}

bool HeightMapTableModel::removeRow(int row, const QModelIndex &parent)
{
    Q_UNUSED(parent)

    m_data.remove(row);
    return true;
}

void HeightMapTableModel::clear()
{
    beginResetModel();
    m_data.clear();
    endResetModel();
}

int HeightMapTableModel::rowCount(const QModelIndex &parent) const
{
    if (parent.isValid())
        return 0;
    return m_data.count();
}

int HeightMapTableModel::columnCount(const QModelIndex &parent) const
{
    if (parent.isValid() || m_data.isEmpty())
        return 0;
    return m_data.first().count();
}

QVariant HeightMapTableModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (role != Qt::DisplayRole || section < 0) return QVariant();
    if (orientation == Qt::Horizontal)
        return QString("X%1").arg(section + 1);
    return QString("Y%1").arg(section + 1);
}

Qt::ItemFlags HeightMapTableModel::flags(const QModelIndex &index) const
{
    if (!index.isValid()) return NULL;
    return QAbstractTableModel::flags(index) | Qt::ItemIsEditable;
}

